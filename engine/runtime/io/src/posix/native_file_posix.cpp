// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "native_file_internal.hpp"

#include <wmoge/platform/unicode.hpp>

#include <algorithm>
#include <limits>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#if WG_PLATFORM_MACOS
    #include <string.h>
    #include <sys/attr.h>
#endif

namespace wmoge::io::native {

    namespace {

        constexpr usize MAX_TRANSFER_SIZE = 64 * 1'024 * 1'024;

        [[nodiscard]] StatusCode to_status(int error) noexcept {
            switch (error) {
                case ENOENT:
                case ENOTDIR:
                    return StatusCode::NotFound;
                case EACCES:
                case EPERM:
                case EROFS:
                case EBUSY:
                case EISDIR:
                case ETXTBSY:
                case EEXIST:
                    return StatusCode::AccessDenied;
                case ENOSPC:
                case EDQUOT:
                    return StatusCode::DiskFull;
                case ENAMETOOLONG:
                    return StatusCode::OutOfCapacity;
                default:
                    // Some systems define ENOTEMPTY and EEXIST as the same value.
                    return error == ENOTEMPTY ? StatusCode::AccessDenied : StatusCode::SystemError;
            }
        }

        [[nodiscard]] Outcome fail(int error) noexcept {
            return {.status = to_status(error), .error = error};
        }

        [[nodiscard]] Outcome check(int result) noexcept {
            return result == 0 ? Outcome{} : fail(errno);
        }

        /** @brief Repeat a call that a signal interrupted. */
        template<typename Call>
        [[nodiscard]] auto retry_interrupted(Call&& call) noexcept {
            for (;;) {
                const auto result = call();
                if (result != -1 || errno != EINTR) {
                    return result;
                }
            }
        }

        [[nodiscard]] FileInfo make_info(const struct stat& data) noexcept {
#if WG_PLATFORM_MACOS
            const timespec& time = data.st_mtimespec;
#else
            const timespec& time = data.st_mtim;
#endif
            const bool is_folder = S_ISDIR(data.st_mode);
            return {
                .type          = is_folder ? FileType::Folder : FileType::File,
                .size          = is_folder ? 0 : static_cast<u64>(data.st_size),
                .modified_time = static_cast<i64>(time.tv_sec) * 1'000'000'000 + static_cast<i64>(time.tv_nsec),
            };
        }

        /** @brief A file system root is stored as an empty path. */
        [[nodiscard]] const char* get_folder(const NativePath& path) noexcept {
            return path.empty() ? "/" : path.c_str();
        }

    } // namespace

    ReadWaiter::ReadWaiter() noexcept = default;
    ReadWaiter::~ReadWaiter()         = default;

    bool ReadWaiter::is_valid() const noexcept {
        return true;
    }

    Status normalize_folder(StringView folder, NativePath& out_folder) noexcept {
        if (!folder.starts_with('/') || folder.find('\0') != StringView::npos || !platform::is_valid_utf8(folder)) {
            return StatusCode::InvalidArgument;
        }

        while (folder.ends_with('/')) {
            folder.remove_suffix(1);
        }

        return out_folder.try_assign(folder) ? StatusCode::Ok : StatusCode::OutOfCapacity;
    }

    Outcome open_file(const NativePath& path, NativeFile& out_file, u64& out_size) noexcept {
        const int file = retry_interrupted([&] { return ::open(path.c_str(), O_RDONLY | O_CLOEXEC); });
        if (file == -1) {
            return fail(errno);
        }

        struct stat data;
        Outcome     outcome = check(::fstat(file, &data));
        if (outcome.is_ok() && S_ISDIR(data.st_mode)) {
            outcome = fail(EISDIR);
        }

        if (!outcome.is_ok()) {
            ::close(file);
            return outcome;
        }

        out_file = file;
        out_size = static_cast<u64>(data.st_size);
        return {};
    }

    Outcome create_file(const NativePath& path, CreateMode mode, NativeFile& out_file) noexcept {
        int flags = O_WRONLY | O_CREAT | O_CLOEXEC;
        switch (mode) {
            case CreateMode::CreateNew:
                flags |= O_EXCL;
                break;
            case CreateMode::Truncate:
                flags |= O_TRUNC;
                break;
            case CreateMode::Append:
                flags |= O_APPEND;
                break;
        }

        constexpr mode_t PERMISSIONS = 0666;
        const int        file        = retry_interrupted([&] { return ::open(path.c_str(), flags, PERMISSIONS); });
        if (file == -1) {
            return fail(errno);
        }

        out_file = file;
        return {};
    }

    Outcome close_file(NativeFile file) noexcept {
        // The descriptor is released even if a signal interrupts the call.
        return ::close(static_cast<int>(file)) == 0 || errno == EINTR ? Outcome{} : fail(errno);
    }

    Outcome read_file(NativeFile file, u64 offset, Span<byte> destination, const ReadWaiter&) noexcept {
        while (!destination.empty()) {
            const usize request = std::min(destination.size(), MAX_TRANSFER_SIZE);
            const auto  size    = retry_interrupted([&] {
                return ::pread(static_cast<int>(file), destination.data(), request, static_cast<off_t>(offset));
            });
            if (size == -1) {
                return fail(errno);
            }

            if (size == 0) {
                return {.status = StatusCode::EndOfData};
            }

            destination = destination.subspan(static_cast<usize>(size));
            offset += static_cast<u64>(size);
        }

        return {};
    }

    Outcome write_file(NativeFile file, Span<const byte> data) noexcept {
        while (!data.empty()) {
            const usize request = std::min(data.size(), MAX_TRANSFER_SIZE);
            const auto  size = retry_interrupted([&] { return ::write(static_cast<int>(file), data.data(), request); });
            if (size <= 0) {
                return fail(size == 0 ? EIO : errno);
            }

            data = data.subspan(static_cast<usize>(size));
        }

        return {};
    }

    Outcome flush_file(NativeFile file) noexcept {
#if WG_PLATFORM_MACOS
        // Ordinary synchronization leaves the data in the cache of the device. Not every file system supports this.
        if (retry_interrupted([&] { return ::fcntl(static_cast<int>(file), F_FULLFSYNC); }) != -1) {
            return {};
        }
#endif
        return check(retry_interrupted([&] { return ::fsync(static_cast<int>(file)); }));
    }

    Outcome get_info(const NativePath& path, FileInfo& out_info) noexcept {
        struct stat data;
        if (::stat(get_folder(path), &data) != 0) {
            return fail(errno);
        }

        out_info = make_info(data);
        return {};
    }

    Outcome enumerate(
        const NativePath& path,
        void (*visitor)(void* context, const FolderEntry& entry),
        void* context
    ) noexcept {
        DIR* const folder = ::opendir(get_folder(path));
        if (!folder) {
            return fail(errno);
        }

        for (;;) {
            errno                     = 0;
            const dirent* const entry = ::readdir(folder);
            if (!entry) {
                break;
            }

            const StringView name{entry->d_name};
            struct stat      data;
            if (name == "." || name == ".." || !platform::is_valid_utf8(name)
                || ::fstatat(::dirfd(folder), entry->d_name, &data, 0) != 0) {
                continue;
            }

            visitor(context, {.name = name, .info = make_info(data)});
        }

        const int error = errno;
        ::closedir(folder);
        return error == 0 ? Outcome{} : fail(error);
    }

    Outcome create_folder(const NativePath& path) noexcept {
        constexpr mode_t PERMISSIONS = 0777;
        if (::mkdir(get_folder(path), PERMISSIONS) == 0) {
            return {};
        }

        const Outcome outcome = fail(errno);
        FileInfo      info;
        const bool    exists = get_info(path, info).is_ok() && info.type == FileType::Folder;
        return exists ? Outcome{} : outcome;
    }

    Outcome flush_folder(const NativePath& path) noexcept {
        const int folder =
            retry_interrupted([&] { return ::open(get_folder(path), O_RDONLY | O_DIRECTORY | O_CLOEXEC); });
        if (folder == -1) {
            return fail(errno);
        }

        const int  result         = retry_interrupted([&] { return ::fsync(folder); });
        const int  error          = result == 0 ? 0 : errno;
        const bool is_unsupported = error == EINVAL || error == ENOTSUP;
        ::close(folder);
        return error == 0 || is_unsupported ? Outcome{} : fail(error);
    }

    Outcome rename(const NativePath& from, const NativePath& to, bool) noexcept {
        return check(::rename(from.c_str(), to.c_str()));
    }

    Outcome remove_file(const NativePath& path) noexcept {
        return check(::unlink(path.c_str()));
    }

    Outcome remove_folder(const NativePath& path) noexcept {
        return check(::rmdir(path.c_str()));
    }

#if WG_PLATFORM_MACOS
    Outcome get_stored_name(const NativePath& path, FixedString<MAX_PATH_SIZE>& out_name) noexcept {
        struct alignas(4) Attributes {
            u32             size;
            attrreference_t name;
            char            text[MAX_PATH_SIZE];
        };

        attrlist request{};
        request.bitmapcount = ATTR_BIT_MAP_COUNT;
        request.commonattr  = ATTR_CMN_NAME;

        Attributes attributes{};
        if (::getattrlist(path.c_str(), &request, &attributes, sizeof(attributes), FSOPT_NOFOLLOW) != 0) {
            return fail(errno);
        }

        const char* const name = reinterpret_cast<const char*>(&attributes.name) + attributes.name.attr_dataoffset;
        return {.status = out_name.try_assign(name) ? StatusCode::Ok : StatusCode::OutOfCapacity};
    }
#endif

    bool is_exists_error(i64 error) noexcept {
        return error == EEXIST;
    }

    u64 get_process_id() noexcept {
        return static_cast<u64>(::getpid());
    }

} // namespace wmoge::io::native
