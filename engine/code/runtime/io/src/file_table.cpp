// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "file_table_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/unicode.hpp>

#include <algorithm>
#include <atomic>

namespace wmoge::io::detail {

    namespace {

        constexpr usize FILE_PAGE_SIZE = 64 * 1'024;

        constinit std::atomic<u64> temporary_file_count{0};

        /** @brief Parent folder of a native path. A file system root is empty or a drive. */
        [[nodiscard]] native::NativePath get_parent(const native::NativePath& path) noexcept {
            return native::NativePath(path.view().substr(0, path.view().rfind('/')));
        }

        [[nodiscard]] bool is_folder(const native::NativePath& path) noexcept {
            FileInfo info;
            return native::get_info(path, info).is_ok() && info.type == FileType::Folder;
        }

        /** @brief Create an empty file with a unique name beside the destination. */
        native::Outcome create_temporary(
            const native::NativePath& folder,
            native::NativePath&       out_path,
            native::NativeFile&       out_file
        ) noexcept {
            for (;;) {
                const u64  count = temporary_file_count.fetch_add(1, std::memory_order_relaxed);
                const auto name  = format<64>("/.wmoge-{:x}-{:x}.tmp", native::get_process_id(), count);
                out_path         = folder;
                if (!out_path.try_append(name)) {
                    return {.status = StatusCode::OutOfCapacity};
                }

                // A crashed process with the same identifier may have left files behind.
                const native::Outcome outcome = native::create_file(out_path, native::CreateMode::CreateNew, out_file);
                if (outcome.is_ok() || !native::is_exists_error(outcome.error)) {
                    return outcome;
                }
            }
        }

        native::Outcome replace_file(const native::NativePath& path, Span<const byte> data, bool is_durable) noexcept {
            const native::NativePath folder  = get_parent(path);
            native::Outcome          outcome = create_folders(folder, is_durable);
            if (!outcome.is_ok()) {
                return outcome;
            }

            native::NativePath temporary;
            native::NativeFile file = native::INVALID_FILE;
            outcome                 = create_temporary(folder, temporary, file);
            if (!outcome.is_ok()) {
                return outcome;
            }

            outcome = native::write_file(file, data);
            if (outcome.is_ok() && is_durable) {
                outcome = native::flush_file(file);
            }

            const native::Outcome closed = native::close_file(file);
            if (outcome.is_ok()) {
                outcome = closed;
            }

            if (outcome.is_ok()) {
                outcome = native::rename(temporary, path, is_durable);
            }

            if (!outcome.is_ok()) {
                static_cast<void>(native::remove_file(temporary));
                return outcome;
            }

            return is_durable ? native::flush_folder(folder) : outcome;
        }

    } // namespace

    Status report(StringView operation, StringView path, const native::Outcome& outcome) noexcept {
        if (outcome.status.is_error() && outcome.status != StatusCode::NotFound) {
            WG_LOG_ERROR(
                LOG_IO,
                "Cannot {} '{}': {}, native error {}",
                operation,
                platform::truncate_utf8(path, MAX_PATH_SIZE),
                outcome.status,
                outcome.error
            );
        }

        return outcome.status;
    }

    void check_blocking([[maybe_unused]] StringView operation, [[maybe_unused]] StringView path) noexcept {
#if WG_ENABLE_NON_RETAIL
        if (!get_execution_context().allow_blocking_io) {
            WG_LOG_ERROR(
                LOG_IO,
                "Work that must not block tries to {} '{}'",
                operation,
                platform::truncate_utf8(path, MAX_PATH_SIZE)
            );
        }
#endif
    }

    FileTable::~FileTable() {
        if (!m_files) {
            return;
        }

        m_files->for_each([](FileHandle, FileState& file) {
            WG_VERIFY(!file.is_writer, "Close file writers before shutting down the file system");
            WG_VERIFY(file.users == 0, "Finish all reads before shutting down the file system");
            WG_LOG_WARNING(LOG_IO, "'{}' was not closed before shutdown", file.path);
            static_cast<void>(native::close_file(file.native));
        });
    }

    Status FileTable::initialize(u32 max_files) noexcept {
        if (max_files == 0) {
            return StatusCode::InvalidArgument;
        }

        constexpr usize SLOT_SIZE = sizeof(FileState) + sizeof(wmoge::detail::SlotInfo);
        constexpr usize PER_PAGE  = (FILE_PAGE_SIZE - alignof(FileState)) / SLOT_SIZE;
        const usize     pages     = (max_files - 1) / PER_PAGE + 1;
        WG_TRY(m_pages.initialize({
            .page_size     = FILE_PAGE_SIZE,
            .initial_pages = pages,
            .max_pages     = pages,
            .domain        = m_allocator.get_domain(),
        }));
        m_files.emplace(m_pages, m_allocator);
        WG_TRY(m_files->try_reserve(max_files, WG_ALLOC_META("io file pool")));
        m_max_files = max_files;
        return StatusCode::Ok;
    }

    Status FileTable::add_root(const RootDesc& desc) noexcept {
        const bool         is_writable = desc.access == RootAccess::ReadWrite;
        native::NativePath folder;
        Status             status = StatusCode::InvalidArgument;
        if (is_valid_root_name(desc.name) && (is_writable || !desc.create_if_missing)) {
            status = native::normalize_folder(desc.folder, folder);
        }

        if (!status) {
            return report("register the root folder", desc.folder, {.status = status});
        }

        if (desc.create_if_missing) {
            WG_TRY(report("create the root folder", desc.folder, create_folders(folder, false)));
        } else if (!is_folder(folder)) {
            WG_LOG_ERROR(LOG_IO, "Folder '{}' of root '{}' does not exist", folder, desc.name);
            return StatusCode::NotFound;
        }

        const std::lock_guard lock(m_mutex);
        if (std::ranges::any_of(m_roots, [&](const Root& root) { return root.name == desc.name; })) {
            WG_LOG_ERROR(LOG_IO, "Root '{}' is already registered", desc.name);
            return StatusCode::InvalidArgument;
        }

        const auto root = std::ranges::find_if(m_roots, [](const Root& entry) { return entry.name.empty(); });
        if (root == m_roots.end()) {
            return StatusCode::OutOfCapacity;
        }

        root->name.assign(desc.name);
        root->folder = folder;
        root->access = desc.access;
        return StatusCode::Ok;
    }

    void FileTable::remove_root(StringView name) noexcept {
        const std::lock_guard lock(m_mutex);
        const auto            root =
            std::ranges::find_if(m_roots, [&](const Root& entry) { return !entry.name.empty() && entry.name == name; });
        WG_VERIFY(root != m_roots.end(), "The root is not registered");
        WG_VERIFY(root->users == 0, "The root is still in use");
        *root = {};
    }

    Status FileTable::acquire(StringView path, PathUse use, Location& out_location) noexcept {
        const Result<PathParts> parts = split_path(path);
        if (!parts) {
            return report("use the malformed path", path, {.status = parts.status()});
        }

        Status status = StatusCode::InvalidArgument;
        if (use != PathUse::WriteMember || !parts.value().location.empty()) {
            const std::lock_guard lock(m_mutex);
            const auto            root =
                std::ranges::find_if(m_roots, [&](const Root& entry) { return entry.name == parts.value().root; });
            if (root != m_roots.end()) {
                if (use == PathUse::Read || root->access == RootAccess::ReadWrite) {
                    ++root->users;
                    out_location = {.root = &*root, .path = path, .location = parts.value().location};
                    return StatusCode::Ok;
                }

                status = StatusCode::AccessDenied;
            }
        }

        return report("use the root of", path, {.status = status});
    }

    void FileTable::release(const Location& location) noexcept {
        const std::lock_guard lock(m_mutex);
        --location.root->users;
    }

    Result<native::NativePath> FileTable::resolve(const Location& location) noexcept {
        native::NativePath path = location.root->folder;
        const bool         is_fit =
            location.location.empty() || (path.try_push_back('/') && path.try_append(location.location));
        if (!is_fit) {
            return report("resolve", location.path, {.status = StatusCode::OutOfCapacity});
        }

        return path;
    }

    Status FileTable::check_case(
        [[maybe_unused]] const Location&           location,
        [[maybe_unused]] const native::NativePath& path
    ) noexcept {
#if WG_ENABLE_NON_RETAIL && !WG_PLATFORM_LINUX
        const StringView   text  = path;
        const usize        first = text.size() - location.location.size();
        native::NativePath stored(text.substr(0, first));
        for (usize begin = first; begin < text.size();) {
            const usize                end = std::min(text.find('/', begin), text.size());
            FixedString<MAX_PATH_SIZE> name;
            if (!native::get_stored_name(native::NativePath(text.substr(0, end)), name).is_ok()) {
                // Reading a folder can be forbidden even if its members are accessible.
                name.assign(text.substr(begin, end - begin));
            }

            const bool is_fit = stored.try_append(name) && (end == text.size() || stored.try_push_back('/'));
            if (!is_fit) {
                return StatusCode::Ok;
            }

            begin = end + 1;
        }

        if (stored != path) {
            WG_LOG_ERROR(
                LOG_IO,
                "The case of '{}' differs from the stored '{}'",
                location.path,
                stored.view().substr(std::min(first, stored.size()))
            );
            return StatusCode::NotFound;
        }
#endif
        return StatusCode::Ok;
    }

    Result<FileHandle> FileTable::open(const Location& location) noexcept {
        const Result<native::NativePath> path = resolve(location);
        if (!path) {
            return path.status();
        }

        Status           status;
        FileState* const file = create_file(location, false, status);
        if (!file) {
            return report("open", location.path, {.status = status});
        }

        status = report("open", location.path, native::open_file(path.value(), file->native, file->size));
        if (status.is_ok()) {
            status = check_case(location, path.value());
        }

        if (!status) {
            if (file->native != native::INVALID_FILE) {
                static_cast<void>(native::close_file(file->native));
            }

            destroy_file(*file);
            return status;
        }

        return file->handle;
    }

    void FileTable::close(FileHandle handle) noexcept {
        native::NativeFile native = native::INVALID_FILE;
        {
            const std::lock_guard lock(m_mutex);
            FileState&            file = m_files->get(handle);
            WG_VERIFY(file.users == 0, "The file still has outstanding reads");
            native = file.native;
            --file.root->users;
            m_files->destroy(handle);
        }

        static_cast<void>(native::close_file(native));
    }

    FileState* FileTable::acquire_file(FileHandle handle) noexcept {
        const std::lock_guard lock(m_mutex);
        FileState* const      file = m_files->find(handle);
        if (file) {
            ++file->users;
        }

        return file;
    }

    void FileTable::release_file(FileState& file) noexcept {
        const std::lock_guard lock(m_mutex);
        --file.users;
    }

    u64 FileTable::get_size(FileHandle handle) const noexcept {
        const std::lock_guard lock(m_mutex);
        return m_files->get(handle).size;
    }

    Result<FileState*> FileTable::open_writer(const Location& location, WriterMode mode) noexcept {
        const Result<native::NativePath> path = resolve(location);
        if (!path) {
            return path.status();
        }

        Status           status;
        FileState* const file = create_file(location, true, status);
        if (!file) {
            return report("open a writer for", location.path, {.status = status});
        }

        native::Outcome outcome = create_folders(get_parent(path.value()), false);
        if (outcome.is_ok()) {
            const bool is_new = mode == WriterMode::Create;
            outcome           = native::create_file(
                path.value(),
                is_new ? native::CreateMode::Truncate : native::CreateMode::Append,
                file->native
            );
        }

        if (!outcome.is_ok()) {
            destroy_file(*file);
            return report("open a writer for", location.path, outcome);
        }

        return file;
    }

    native::Outcome FileTable::close_writer(FileState& file) noexcept {
        const native::Outcome outcome = native::close_file(file.native);
        destroy_file(file);
        return outcome;
    }

    Status FileTable::write_file(const Location& location, Span<const byte> data, Durability durability) noexcept {
        const Result<native::NativePath> path = resolve(location);
        if (!path) {
            return path.status();
        }

        return report("replace", location.path, replace_file(path.value(), data, durability == Durability::Durable));
    }

    FileState* FileTable::create_file(const Location& location, bool is_writer, Status& out_status) noexcept {
        const std::lock_guard lock(m_mutex);
        bool                  is_written = false;
        if (is_writer) {
            m_files->for_each([&](FileHandle, const FileState& file) {
                is_written |= file.is_writer && file.path == location.path;
            });
        }

        if (is_written || m_files->size() == m_max_files) {
            out_status = is_written ? StatusCode::AccessDenied : StatusCode::OutOfCapacity;
            return nullptr;
        }

        const FileHandle handle = m_files->emplace();
        FileState&       file   = m_files->get(handle);
        file.handle             = handle;
        file.root               = location.root;
        file.is_writer          = is_writer;
        file.path.assign(location.path);
        ++file.root->users;
        return &file;
    }

    void FileTable::destroy_file(FileState& file) noexcept {
        const std::lock_guard lock(m_mutex);
        --file.root->users;
        m_files->destroy(file.handle);
    }

    native::Outcome create_folders(const native::NativePath& path, bool is_durable) noexcept {
        if (is_folder(path)) {
            return {};
        }

        const StringView text = path;
        usize            size = text.size();
        while (size > 0 && !is_folder(native::NativePath(text.substr(0, size)))) {
            const usize slash = text.rfind('/', size - 1);
            size              = slash == StringView::npos ? 0 : slash;
        }

        while (size < text.size()) {
            const native::NativePath parent(text.substr(0, size));
            size                    = std::min(text.find('/', size + 1), text.size());
            native::Outcome outcome = native::create_folder(native::NativePath(text.substr(0, size)));
            if (outcome.is_ok() && is_durable) {
                outcome = native::flush_folder(parent);
            }

            if (!outcome.is_ok()) {
                return outcome;
            }
        }

        return {};
    }

} // namespace wmoge::io::detail
