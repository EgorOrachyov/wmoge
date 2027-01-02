// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_writer.hpp>

#include <memory>
#include <type_traits>

namespace wmoge::io {

    class AsyncIo;

    struct File;
    using FileHandle = Handle<File>;

    enum class RootAccess : u8 {
        Read,
        ReadWrite,
    };

    /** @brief Maps a root name to one native folder. Both views are copied. */
    struct RootDesc {
        StringView name;
        StringView folder; ///< Absolute native path in UTF-8.
        RootAccess access            = RootAccess::Read;
        bool       create_if_missing = false; ///< Also creates parent folders. Requires write access.
    };

    /** @brief Protection of a replaced file against interruptions. */
    enum class Durability : u8 {
        Durable,     ///< Old or new contents survive a crash and power loss. For saves, settings and authored files.
        Rebuildable, ///< Survives a crash only. Readers validate with a checksum. For caches.
    };

    enum class WriterMode : u8 {
        Create, ///< Start with an empty file.
        Append, ///< Continue at the end of an existing file.
    };

    enum class FileType : u8 {
        File,
        Folder,
    };

    struct FileInfo {
        FileType type          = FileType::File;
        u64      size          = 0; ///< Bytes. Zero for folders.
        i64      modified_time = 0; ///< Nanoseconds since 1970-01-01 UTC.
    };

    /** @brief One member of a folder. The name is valid during the visit. */
    struct FolderEntry {
        StringView name;
        FileInfo   info;
    };

    struct FileSystemDesc {
        MemoryDomainId memory_domain = 0;   ///< Charged for all storage of the system.
        u32            max_files     = 256; ///< Open files and writers.
    };

    /**
     * @brief Maps virtual paths to native files and performs blocking operations.
     *
     * Failures other than absence are logged once. Malformed paths, unknown roots and stale files yield
     * InvalidArgument. Writing below a read-only root yields AccessDenied. Nothing is allocated after initialization.
     *
     * @par Thread safety
     * Use from any thread that may block. Initialization and shutdown need exclusive access.
     */
    class FileSystem {
    public:
        static constexpr usize MAX_ROOTS = 64;

        explicit FileSystem(MemoryDomainId memory_domain = 0) noexcept
            : m_allocator(memory_domain) {}
        ~FileSystem() { shutdown(); }

        FileSystem(const FileSystem&)            = delete;
        FileSystem& operator=(const FileSystem&) = delete;

        /** @brief Reserve all storage. The memory domain is fixed by the constructor. */
        WG_ENGINE_API Status initialize(const FileSystemDesc& desc) noexcept;

        /** @brief Close remaining files. Open writers are fatal. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Return NotFound for a missing folder and InvalidArgument for a duplicate or invalid name. */
        WG_ENGINE_API Status add_root(const RootDesc& desc) noexcept;

        /** @brief Requires that no open file or request uses the root, enforced in every build. */
        WG_ENGINE_API void remove_root(StringView name) noexcept;

        /** @brief Open a file for reading at explicit offsets from any number of threads. */
        [[nodiscard]] WG_ENGINE_API Result<FileHandle> open(StringView path) noexcept;

        /** @brief Requires that no read of the file is outstanding, enforced in every build. */
        WG_ENGINE_API void close(FileHandle file) noexcept;

        /** @brief Size when the file was opened. */
        [[nodiscard]] WG_ENGINE_API u64 get_size(FileHandle file) const noexcept;

        /** @brief Fill the whole destination or fail. Reading past the end yields EndOfData. */
        WG_ENGINE_API Status read(FileHandle file, u64 offset, Span<byte> destination) noexcept;

        [[nodiscard]] WG_ENGINE_API Result<FileInfo> get_info(StringView path) noexcept;

        /** @brief Replace the whole file and create missing folders. On failure the original stays untouched. */
        WG_ENGINE_API Status
        write_file(StringView path, Span<const byte> data, Durability durability = Durability::Durable) noexcept;

        /** @brief Create missing folders and open the file. A second writer of the path yields AccessDenied. */
        [[nodiscard]] WG_ENGINE_API Result<FileWriter> open_writer(StringView path, WriterMode mode) noexcept;

        /** @brief Call visitor(const FolderEntry&) for each member of one folder in unspecified order. */
        template<typename Visitor>
        Status enumerate(StringView path, Visitor&& visitor) noexcept {
            using Target = std::remove_reference_t<Visitor>;
            return enumerate_impl(
                path,
                [](void* context, const FolderEntry& entry) { (*static_cast<Target*>(context))(entry); },
                const_cast<std::remove_const_t<Target>*>(std::addressof(visitor))
            );
        }

        /** @brief Create a folder and its missing parents. An existing folder is a success. */
        WG_ENGINE_API Status create_directories(StringView path) noexcept;

        /** @brief Move a file or folder within one volume. An existing destination file is replaced atomically. */
        WG_ENGINE_API Status rename(StringView from, StringView to) noexcept;

        WG_ENGINE_API Status remove_file(StringView path) noexcept;

        /** @brief Remove an empty folder. Return AccessDenied if it has members. */
        WG_ENGINE_API Status remove_directory(StringView path) noexcept;

    private:
        friend class AsyncIo;

        using EntryVisitor = void (*)(void* context, const FolderEntry& entry);

        WG_ENGINE_API Status enumerate_impl(StringView path, EntryVisitor visitor, void* context) noexcept;

    private:
        SystemAllocator    m_allocator;
        detail::FileTable* m_table = nullptr;
    };

} // namespace wmoge::io
