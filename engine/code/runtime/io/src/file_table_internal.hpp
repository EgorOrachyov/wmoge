// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "native_file_internal.hpp"

#include <wmoge/core/containers/pool.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>

#include <array>
#include <mutex>

namespace wmoge::io::detail {

    struct Root {
        FixedString<MAX_ROOT_NAME_SIZE> name; ///< Empty for a free entry.
        native::NativePath              folder;
        RootAccess                      access = RootAccess::Read;
        u32                             users  = 0; ///< Open files, requests and running operations.
    };

    struct FileState {
        FileHandle                 handle;
        Root*                      root      = nullptr;
        native::NativeFile         native    = native::INVALID_FILE;
        u64                        size      = 0;
        u32                        users     = 0; ///< Outstanding reads.
        bool                       is_writer = false;
        FixedString<MAX_PATH_SIZE> path;
    };

    /** @brief A valid path whose root stays registered until release. The path is borrowed. */
    struct Location {
        Root*      root = nullptr;
        StringView path;
        StringView location;
    };

    enum class PathUse : u8 {
        Read,
        Write,       ///< Requires write access.
        WriteMember, ///< Also excludes the root folder itself.
    };

    /** @brief Log a failure unless it reports ordinary absence, and return its status. */
    Status report(StringView operation, StringView path, const native::Outcome& outcome) noexcept;

    /** @brief Flag blocking calls from work that must not wait for files. */
    void check_blocking(StringView operation, StringView path) noexcept;

    /** @brief Roots and open files, shared by blocking and asynchronous operations. */
    class FileTable {
    public:
        explicit FileTable(SystemAllocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~FileTable();

        FileTable(const FileTable&)            = delete;
        FileTable& operator=(const FileTable&) = delete;

        Status initialize(u32 max_files) noexcept;

        Status add_root(const RootDesc& desc) noexcept;
        void remove_root(StringView name) noexcept;

        /** @brief Validate a path and keep its root registered until release. */
        Status acquire(StringView path, PathUse use, Location& out_location) noexcept;
        void release(const Location& location) noexcept;

        [[nodiscard]] static Result<native::NativePath> resolve(const Location& location) noexcept;

        /** @brief Return NotFound where the spelling of an existing path differs in case. */
        static Status check_case(const Location& location, const native::NativePath& path) noexcept;

        Result<FileHandle> open(const Location& location) noexcept;
        void close(FileHandle handle) noexcept;

        /** @brief Keep a file open for one read. Return null for a stale handle. */
        FileState* acquire_file(FileHandle handle) noexcept;
        void release_file(FileState& file) noexcept;
        [[nodiscard]] u64 get_size(FileHandle handle) const noexcept;

        Result<FileState*> open_writer(const Location& location, WriterMode mode) noexcept;
        native::Outcome close_writer(FileState& file) noexcept;

        Status write_file(const Location& location, Span<const byte> data, Durability durability) noexcept;

    private:
        /** @brief Take a file slot, or return null if none is free or another writer uses the path. */
        FileState* create_file(const Location& location, bool is_writer, Status& out_status) noexcept;
        void destroy_file(FileState& file) noexcept;

    private:
        SystemAllocator&                        m_allocator;
        PageAllocator                           m_pages;
        mutable std::mutex                      m_mutex; ///< Protects the roots and the pool, never held during IO.
        std::array<Root, FileSystem::MAX_ROOTS> m_roots;
        Optional<Pool<FileState, File>>         m_files;
        u32                                     m_max_files = 0;
    };

    /** @brief Create a folder and its missing parents. */
    native::Outcome create_folders(const native::NativePath& path, bool is_durable) noexcept;

} // namespace wmoge::io::detail
