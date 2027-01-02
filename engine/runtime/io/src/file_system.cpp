// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/file_system.hpp>

#include "file_table_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <memory>

namespace wmoge::io {

    namespace {

        /** @brief Keeps the root of a path registered during one blocking operation. */
        class LocationScope {
        public:
            LocationScope(detail::FileTable& table, StringView path, detail::PathUse use) noexcept
                : m_table(table),
                  m_status(table.acquire(path, use, m_location)) {}

            ~LocationScope() {
                if (m_status) {
                    m_table.release(m_location);
                }
            }

            LocationScope(const LocationScope&)            = delete;
            LocationScope& operator=(const LocationScope&) = delete;

            [[nodiscard]] Status status() const noexcept { return m_status; }
            [[nodiscard]] const detail::Location& get() const noexcept { return m_location; }

        private:
            detail::FileTable& m_table;
            detail::Location   m_location;
            Status             m_status;
        };

        /** @brief Run operation(const NativePath&) for a virtual path and report its outcome. */
        template<typename Operation>
        Status run_on_path(
            detail::FileTable& table,
            StringView         name,
            StringView         path,
            detail::PathUse    use,
            Operation&&        operation
        ) noexcept {
            detail::check_blocking(name, path);
            const LocationScope scope(table, path, use);
            WG_TRY(scope.status());
            const Result<native::NativePath> native_path = detail::FileTable::resolve(scope.get());
            WG_TRY(native_path.status());
            return detail::report(name, path, operation(native_path.value()));
        }

    } // namespace

    Status FileSystem::initialize(const FileSystemDesc& desc) noexcept {
        WG_VERIFY(!m_table, "The file system is already initialized");
        void* const storage = m_allocator.try_allocate(
            sizeof(detail::FileTable),
            alignof(detail::FileTable),
            WG_ALLOC_META("io file table")
        );
        if (!storage) {
            return StatusCode::OutOfMemory;
        }

        m_table             = std::construct_at(static_cast<detail::FileTable*>(storage), m_allocator);
        const Status status = m_table->initialize(desc.max_files);
        if (!status) {
            shutdown();
        }

        return status;
    }

    void FileSystem::shutdown() noexcept {
        if (m_table) {
            std::destroy_at(m_table);
            m_allocator.deallocate(m_table);
            m_table = nullptr;
        }
    }

    Status FileSystem::add_root(const RootDesc& desc) noexcept {
        WG_VERIFY(m_table != nullptr);
        detail::check_blocking("register the root folder", desc.folder);
        return m_table->add_root(desc);
    }

    void FileSystem::remove_root(StringView name) noexcept {
        WG_VERIFY(m_table != nullptr);
        m_table->remove_root(name);
    }

    Result<FileHandle> FileSystem::open(StringView path) noexcept {
        WG_PROFILE_SCOPE("open file");
        WG_VERIFY(m_table != nullptr);
        detail::check_blocking("open", path);
        const LocationScope scope(*m_table, path, detail::PathUse::Read);
        if (!scope.status()) {
            return scope.status();
        }

        return m_table->open(scope.get());
    }

    void FileSystem::close(FileHandle file) noexcept {
        WG_VERIFY(m_table != nullptr);
        m_table->close(file);
    }

    u64 FileSystem::get_size(FileHandle file) const noexcept {
        WG_VERIFY(m_table != nullptr);
        return m_table->get_size(file);
    }

    Status FileSystem::read(FileHandle file, u64 offset, Span<byte> destination) noexcept {
        WG_PROFILE_SCOPE("read file");
        WG_VERIFY(m_table != nullptr);
        detail::FileState* const state = m_table->acquire_file(file);
        if (!state) {
            return StatusCode::InvalidArgument;
        }

        detail::check_blocking("read", state->path);
        const native::ReadWaiter waiter;
        const native::Outcome    outcome = waiter.is_valid()
                                               ? native::read_file(state->native, offset, destination, waiter)
                                               : native::Outcome{.status = StatusCode::SystemError};
        const Status             status  = detail::report("read", state->path, outcome);
        m_table->release_file(*state);
        return status;
    }

    Result<FileInfo> FileSystem::get_info(StringView path) noexcept {
        WG_VERIFY(m_table != nullptr);
        detail::check_blocking("inspect", path);
        const LocationScope scope(*m_table, path, detail::PathUse::Read);
        if (!scope.status()) {
            return scope.status();
        }

        const Result<native::NativePath> native_path = detail::FileTable::resolve(scope.get());
        if (!native_path) {
            return native_path.status();
        }

        FileInfo info;
        Status   status = detail::report("inspect", path, native::get_info(native_path.value(), info));
        if (status.is_ok()) {
            status = detail::FileTable::check_case(scope.get(), native_path.value());
        }

        if (!status) {
            return status;
        }

        return info;
    }

    Status FileSystem::write_file(StringView path, Span<const byte> data, Durability durability) noexcept {
        WG_PROFILE_SCOPE("replace file");
        WG_VERIFY(m_table != nullptr);
        detail::check_blocking("replace", path);
        const LocationScope scope(*m_table, path, detail::PathUse::WriteMember);
        WG_TRY(scope.status());
        return m_table->write_file(scope.get(), data, durability);
    }

    Result<FileWriter> FileSystem::open_writer(StringView path, WriterMode mode) noexcept {
        WG_VERIFY(m_table != nullptr);
        detail::check_blocking("open a writer for", path);
        const LocationScope scope(*m_table, path, detail::PathUse::WriteMember);
        if (!scope.status()) {
            return scope.status();
        }

        const Result<detail::FileState*> file = m_table->open_writer(scope.get(), mode);
        if (!file) {
            return file.status();
        }

        return FileWriter(*m_table, *file.value());
    }

    Status FileSystem::create_directories(StringView path) noexcept {
        WG_VERIFY(m_table != nullptr);
        return run_on_path(*m_table, "create the folder", path, detail::PathUse::Write, [](const auto& native_path) {
            return detail::create_folders(native_path, false);
        });
    }

    Status FileSystem::rename(StringView from, StringView to) noexcept {
        WG_VERIFY(m_table != nullptr);
        const LocationScope target(*m_table, to, detail::PathUse::WriteMember);
        WG_TRY(target.status());
        const Result<native::NativePath> native_to = detail::FileTable::resolve(target.get());
        WG_TRY(native_to.status());
        return run_on_path(*m_table, "rename", from, detail::PathUse::WriteMember, [&](const auto& native_from) {
            return native::rename(native_from, native_to.value(), false);
        });
    }

    Status FileSystem::remove_file(StringView path) noexcept {
        WG_VERIFY(m_table != nullptr);
        return run_on_path(*m_table, "remove the file", path, detail::PathUse::WriteMember, native::remove_file);
    }

    Status FileSystem::remove_directory(StringView path) noexcept {
        WG_VERIFY(m_table != nullptr);
        return run_on_path(*m_table, "remove the folder", path, detail::PathUse::WriteMember, native::remove_folder);
    }

    Status FileSystem::enumerate_impl(StringView path, EntryVisitor visitor, void* context) noexcept {
        WG_VERIFY(m_table != nullptr);
        return run_on_path(*m_table, "enumerate", path, detail::PathUse::Read, [&](const auto& native_path) {
            return native::enumerate(native_path, visitor, context);
        });
    }

} // namespace wmoge::io
