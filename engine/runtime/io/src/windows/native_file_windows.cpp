// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "native_file_internal.hpp"

#include <wmoge/core/result.hpp>
#include <wmoge/platform/unicode.hpp>

#include <algorithm>
#include <cstddef>
#include <string_view>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace wmoge::io::native {

    namespace {

        static_assert(sizeof(wchar_t) == sizeof(char16_t));
        static_assert(sizeof(HANDLE) == sizeof(NativeFile));

        constexpr DWORD MAX_TRANSFER_SIZE = 64 * 1'024 * 1'024;
        constexpr DWORD SHARE_ALL         = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

        [[nodiscard]] StatusCode to_status(DWORD error) noexcept {
            switch (error) {
                case ERROR_SUCCESS:
                    return StatusCode::Ok;
                case ERROR_FILE_NOT_FOUND:
                case ERROR_PATH_NOT_FOUND:
                case ERROR_DIRECTORY:
                case ERROR_BAD_NETPATH:
                case ERROR_BAD_NET_NAME:
                    return StatusCode::NotFound;
                case ERROR_ACCESS_DENIED:
                case ERROR_SHARING_VIOLATION:
                case ERROR_LOCK_VIOLATION:
                case ERROR_WRITE_PROTECT:
                case ERROR_DELETE_PENDING:
                case ERROR_USER_MAPPED_FILE:
                case ERROR_DIR_NOT_EMPTY:
                case ERROR_ALREADY_EXISTS:
                case ERROR_FILE_EXISTS:
                    return StatusCode::AccessDenied;
                case ERROR_HANDLE_EOF:
                    return StatusCode::EndOfData;
                case ERROR_DISK_FULL:
                case ERROR_HANDLE_DISK_FULL:
                case ERROR_DISK_QUOTA_EXCEEDED:
                    return StatusCode::DiskFull;
                case ERROR_FILENAME_EXCED_RANGE:
                    return StatusCode::OutOfCapacity;
                default:
                    return StatusCode::SystemError;
            }
        }

        [[nodiscard]] Outcome fail(DWORD error) noexcept {
            const StatusCode status = to_status(error);
            return {.status = status == StatusCode::Ok ? StatusCode::SystemError : status, .error = error};
        }

        [[nodiscard]] Outcome fail_last() noexcept {
            return fail(GetLastError());
        }

        [[nodiscard]] Outcome check(BOOL result) noexcept {
            return result ? Outcome{} : fail_last();
        }

        [[nodiscard]] HANDLE to_handle(NativeFile file) noexcept {
            return reinterpret_cast<HANDLE>(file);
        }

        /** @brief Extended-length form of a path, optionally with a suffix. */
        class WidePath {
        public:
            explicit WidePath(StringView path, std::wstring_view suffix = {}) noexcept {
                std::wstring_view prefix = L"\\\\?\\";
                if (path.starts_with("//?/")) {
                    prefix = {};
                } else if (path.starts_with("//")) {
                    prefix = L"\\\\?\\UNC\\";
                    path.remove_prefix(2);
                }

                wchar_t*   end       = std::ranges::copy(prefix, m_text).out;
                const auto converted = platform::convert_to_utf16(
                    path,
                    {reinterpret_cast<char16_t*>(end), static_cast<usize>(m_text + CAPACITY - end)}
                );
                if (!converted) {
                    m_text[0] = L'\0';
                    return;
                }

                wchar_t* const text_end = end + converted.value().size();
                std::replace(end, text_end, L'/', L'\\');
                if (path.ends_with(':')) {
                    suffix = suffix.empty() ? std::wstring_view{L"\\"} : suffix;
                }

                *std::ranges::copy(suffix, text_end).out = L'\0';
            }

            [[nodiscard]] const wchar_t* c_str() const noexcept { return m_text; }

        private:
            static constexpr usize CAPACITY   = MAX_PATH_SIZE + 16;
            static constexpr usize MAX_SUFFIX = 4;

            wchar_t m_text[CAPACITY + MAX_SUFFIX];
        };

        [[nodiscard]] u64 combine(DWORD high, DWORD low) noexcept {
            return (static_cast<u64>(high) << 32) | low;
        }

        [[nodiscard]] FileInfo make_info(DWORD attributes, u64 size, FILETIME time) noexcept {
            // File times count 100 ns intervals since 1601-01-01.
            constexpr i64 UNIX_EPOCH = 116'444'736'000'000'000;
            const bool    is_folder  = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const i64     ticks      = static_cast<i64>(combine(time.dwHighDateTime, time.dwLowDateTime));
            return {
                .type          = is_folder ? FileType::Folder : FileType::File,
                .size          = is_folder ? 0 : size,
                .modified_time = (ticks - UNIX_EPOCH) * 100,
            };
        }

        /** @brief Rename a file and replace the destination even while readers have it open. Sets the last error. */
        [[nodiscard]] bool
        rename_with_posix_semantics(const WidePath& from, const WidePath& to, bool is_durable) noexcept {
            const DWORD  access = DELETE | SYNCHRONIZE | (is_durable ? GENERIC_WRITE : 0);
            const HANDLE file   = CreateFileW(
                from.c_str(),
                access,
                SHARE_ALL,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                nullptr
            );
            if (file == INVALID_HANDLE_VALUE) {
                return false;
            }

            const std::wstring_view             name{to.c_str()};
            alignas(FILE_RENAME_INFO) std::byte storage[sizeof(FILE_RENAME_INFO) + sizeof(WidePath)]{};
            auto&                               info = *reinterpret_cast<FILE_RENAME_INFO*>(storage);
            info.Flags          = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
            info.FileNameLength = static_cast<DWORD>(name.size() * sizeof(wchar_t));
            std::ranges::copy(name, info.FileName);

            const bool is_renamed =
                SetFileInformationByHandle(file, FileRenameInfoEx, storage, static_cast<DWORD>(sizeof(storage)))
                && (!is_durable || FlushFileBuffers(file));
            const DWORD error = GetLastError();
            CloseHandle(file);
            SetLastError(error);
            return is_renamed;
        }

        /** @brief Retry while a virus scanner or indexer briefly holds the file, for about a quarter second. */
        template<typename Operation>
        [[nodiscard]] Outcome retry_while_held(Operation&& operation) noexcept {
            constexpr DWORD MAX_DELAY_MS = 128;
            for (DWORD delay = 1;; delay *= 2) {
                if (operation()) {
                    return {};
                }

                const DWORD error   = GetLastError();
                const bool  is_held = error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION
                                      || error == ERROR_LOCK_VIOLATION || error == ERROR_USER_MAPPED_FILE;
                if (!is_held || delay > MAX_DELAY_MS) {
                    return fail(error);
                }

                Sleep(delay);
            }
        }

    } // namespace

    ReadWaiter::ReadWaiter() noexcept
        : m_native(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

    ReadWaiter::~ReadWaiter() {
        if (m_native) {
            CloseHandle(m_native);
        }
    }

    bool ReadWaiter::is_valid() const noexcept {
        return m_native != nullptr;
    }

    Status normalize_folder(StringView folder, NativePath& out_folder) noexcept {
        const auto is_slash = [](char c) { return c == '/' || c == '\\'; };
        const bool is_drive = folder.size() >= 3 && folder[1] == ':' && is_slash(folder[2]);
        const bool is_share = folder.size() >= 3 && is_slash(folder[0]) && is_slash(folder[1]);
        if (!is_drive && !is_share) {
            return StatusCode::InvalidArgument;
        }

        wchar_t    wide[MAX_PATH_SIZE + 1];
        const auto converted = platform::convert_to_utf16(folder, {reinterpret_cast<char16_t*>(wide), std::size(wide)});
        if (!converted) {
            return converted.status();
        }

        // Extended-length paths bypass the resolution of relative segments.
        wchar_t     full[MAX_PATH_SIZE + 1];
        const DWORD size = GetFullPathNameW(wide, static_cast<DWORD>(std::size(full)), full, nullptr);
        if (size == 0) {
            return StatusCode::InvalidArgument;
        }

        if (size >= std::size(full)) {
            return StatusCode::OutOfCapacity;
        }

        char       text[MAX_PATH_SIZE + 1];
        const auto result = platform::convert_to_utf8({reinterpret_cast<const char16_t*>(full), size}, text);
        if (!result) {
            return result.status();
        }

        std::ranges::replace(text, '\\', '/');
        StringView path = result.value();
        while (path.ends_with('/')) {
            path.remove_suffix(1);
        }

        out_folder.assign(path);
        return StatusCode::Ok;
    }

    Outcome open_file(const NativePath& path, NativeFile& out_file, u64& out_size) noexcept {
        const HANDLE file = CreateFileW(
            WidePath(path).c_str(),
            GENERIC_READ,
            SHARE_ALL,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED,
            nullptr
        );
        if (file == INVALID_HANDLE_VALUE) {
            return fail_last();
        }

        LARGE_INTEGER size;
        if (!GetFileSizeEx(file, &size)) {
            const Outcome outcome = fail_last();
            CloseHandle(file);
            return outcome;
        }

        out_file = reinterpret_cast<NativeFile>(file);
        out_size = static_cast<u64>(size.QuadPart);
        return {};
    }

    Outcome create_file(const NativePath& path, CreateMode mode, NativeFile& out_file) noexcept {
        DWORD disposition = CREATE_NEW;
        if (mode != CreateMode::CreateNew) {
            disposition = mode == CreateMode::Truncate ? CREATE_ALWAYS : OPEN_ALWAYS;
        }

        const HANDLE file = CreateFileW(
            WidePath(path).c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr,
            disposition,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (file == INVALID_HANDLE_VALUE) {
            return fail_last();
        }

        if (mode == CreateMode::Append && !SetFilePointerEx(file, {}, nullptr, FILE_END)) {
            const Outcome outcome = fail_last();
            CloseHandle(file);
            return outcome;
        }

        out_file = reinterpret_cast<NativeFile>(file);
        return {};
    }

    Outcome close_file(NativeFile file) noexcept {
        return check(CloseHandle(to_handle(file)));
    }

    Outcome read_file(NativeFile file, u64 offset, Span<byte> destination, const ReadWaiter& waiter) noexcept {
        while (!destination.empty()) {
            OVERLAPPED overlapped{};
            overlapped.Offset     = static_cast<DWORD>(offset);
            overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
            overlapped.hEvent     = waiter.get_native();

            const DWORD request = static_cast<DWORD>(std::min<usize>(destination.size(), MAX_TRANSFER_SIZE));
            DWORD       size    = 0;
            if (!ReadFile(to_handle(file), destination.data(), request, nullptr, &overlapped)
                && GetLastError() != ERROR_IO_PENDING) {
                return fail_last();
            }

            if (!GetOverlappedResult(to_handle(file), &overlapped, &size, TRUE)) {
                return fail_last();
            }

            if (size == 0) {
                return fail(ERROR_HANDLE_EOF);
            }

            destination = destination.subspan(size);
            offset += size;
        }

        return {};
    }

    Outcome write_file(NativeFile file, Span<const byte> data) noexcept {
        while (!data.empty()) {
            const DWORD request = static_cast<DWORD>(std::min<usize>(data.size(), MAX_TRANSFER_SIZE));
            DWORD       size    = 0;
            if (!WriteFile(to_handle(file), data.data(), request, &size, nullptr)) {
                return fail_last();
            }

            if (size == 0) {
                return fail(ERROR_WRITE_FAULT);
            }

            data = data.subspan(size);
        }

        return {};
    }

    Outcome flush_file(NativeFile file) noexcept {
        return check(FlushFileBuffers(to_handle(file)));
    }

    Outcome get_info(const NativePath& path, FileInfo& out_info) noexcept {
        WIN32_FILE_ATTRIBUTE_DATA data;
        if (!GetFileAttributesExW(WidePath(path).c_str(), GetFileExInfoStandard, &data)) {
            return fail_last();
        }

        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            out_info =
                make_info(data.dwFileAttributes, combine(data.nFileSizeHigh, data.nFileSizeLow), data.ftLastWriteTime);
            return {};
        }

        // Follow the link, because the attributes above describe the link itself.
        const HANDLE file = CreateFileW(
            WidePath(path).c_str(),
            FILE_READ_ATTRIBUTES,
            SHARE_ALL,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,
            nullptr
        );
        if (file == INVALID_HANDLE_VALUE) {
            return fail_last();
        }

        BY_HANDLE_FILE_INFORMATION info;
        const Outcome              outcome = check(GetFileInformationByHandle(file, &info));
        CloseHandle(file);
        if (outcome.is_ok()) {
            out_info =
                make_info(info.dwFileAttributes, combine(info.nFileSizeHigh, info.nFileSizeLow), info.ftLastWriteTime);
        }

        return outcome;
    }

    Outcome enumerate(
        const NativePath& path,
        void (*visitor)(void* context, const FolderEntry& entry),
        void* context
    ) noexcept {
        WIN32_FIND_DATAW data;
        const HANDLE     search = FindFirstFileExW(
            WidePath(path, L"\\*").c_str(),
            FindExInfoBasic,
            &data,
            FindExSearchNameMatch,
            nullptr,
            FIND_FIRST_EX_LARGE_FETCH
        );
        if (search == INVALID_HANDLE_VALUE) {
            return fail_last();
        }

        do {
            const std::wstring_view wide{data.cFileName};
            char                    buffer[MAX_PATH_SIZE + 1];
            const auto              name =
                platform::convert_to_utf8({reinterpret_cast<const char16_t*>(wide.data()), wide.size()}, buffer);
            if (name && wide != L"." && wide != L"..") {
                const u64 size = combine(data.nFileSizeHigh, data.nFileSizeLow);
                visitor(
                    context,
                    {.name = name.value(), .info = make_info(data.dwFileAttributes, size, data.ftLastWriteTime)}
                );
            }
        } while (FindNextFileW(search, &data));

        const DWORD error = GetLastError();
        FindClose(search);
        return error == ERROR_NO_MORE_FILES ? Outcome{} : fail(error);
    }

    Outcome create_folder(const NativePath& path) noexcept {
        if (CreateDirectoryW(WidePath(path).c_str(), nullptr)) {
            return {};
        }

        const Outcome outcome = fail_last();
        FileInfo      info;
        const bool    exists = get_info(path, info).is_ok() && info.type == FileType::Folder;
        return exists ? Outcome{} : outcome;
    }

    Outcome flush_folder(const NativePath&) noexcept {
        return {};
    }

    Outcome rename(const NativePath& from, const NativePath& to, bool is_durable) noexcept {
        const WidePath wide_from(from);
        const WidePath wide_to(to);
        const DWORD    flags = MOVEFILE_REPLACE_EXISTING | (is_durable ? MOVEFILE_WRITE_THROUGH : 0);
        return retry_while_held([&] {
            if (rename_with_posix_semantics(wide_from, wide_to, is_durable)) {
                return true;
            }

            // Older and remote file systems lack these semantics.
            const DWORD error = GetLastError();
            const bool  is_unsupported =
                error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_SUPPORTED || error == ERROR_INVALID_FUNCTION;
            return is_unsupported && MoveFileExW(wide_from.c_str(), wide_to.c_str(), flags) != FALSE;
        });
    }

    Outcome remove_file(const NativePath& path) noexcept {
        return check(DeleteFileW(WidePath(path).c_str()));
    }

    Outcome remove_folder(const NativePath& path) noexcept {
        return check(RemoveDirectoryW(WidePath(path).c_str()));
    }

    Outcome get_stored_name(const NativePath& path, FixedString<MAX_PATH_SIZE>& out_name) noexcept {
        WIN32_FIND_DATAW data;
        const HANDLE     search =
            FindFirstFileExW(WidePath(path).c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, 0);
        if (search == INVALID_HANDLE_VALUE) {
            return fail_last();
        }

        FindClose(search);
        const std::wstring_view wide{data.cFileName};
        char                    buffer[MAX_PATH_SIZE + 1];
        const auto              name =
            platform::convert_to_utf8({reinterpret_cast<const char16_t*>(wide.data()), wide.size()}, buffer);
        if (!name) {
            return {.status = name.status()};
        }

        out_name.assign(name.value());
        return {};
    }

    bool is_exists_error(i64 error) noexcept {
        return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
    }

    u64 get_process_id() noexcept {
        return GetCurrentProcessId();
    }

} // namespace wmoge::io::native
