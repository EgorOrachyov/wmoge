// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/save/save_buffer.hpp>

#include <type_traits>

namespace wmoge::save::detail {

    inline constexpr u32   FILE_MAGIC     = 0x56'53'47'57; ///< "WGSV".
    inline constexpr u32   FORMAT_VERSION = 1;
    inline constexpr usize BLOCK_SIZE     = 256 * 1'024;  ///< Independently compressed bytes.
    inline constexpr u64   MAX_FILE_SIZE  = u64{1} << 30; ///< Limits what a damaged file can request.
    inline constexpr u32   MAX_SECTIONS   = 1'024;

    /**
     * @brief Start of a save file, followed by the sections and their data.
     *
     * The data of a section consists of the stored size of each block, followed by the blocks. A block that does not
     * shrink is stored without compression.
     */
    struct FileHeader {
        u32  magic          = FILE_MAGIC;
        u32  format_version = FORMAT_VERSION;
        u64  number         = 0; ///< Grows with every save.
        i64  date           = 0; ///< Seconds since 1970-01-01 UTC.
        f64  play_time      = 0; ///< Seconds.
        u64  file_size      = 0;
        u32  game_version   = 0;
        u32  section_count  = 0;
        char game[64]{}; // Texts end with zeros.
        char build[64]{};
        char scene[128]{};
        char title[128]{};
        u64  sections_checksum = 0;
        u64  checksum          = 0; ///< Of all previous bytes.
    };

    struct FileSection {
        StringId name;
        u64      offset      = 0; ///< Bytes from the start of the file.
        u64      stored_size = 0;
        u64      size        = 0; ///< Original bytes.
        u64      checksum    = 0; ///< Of the stored bytes.
        u32      version     = 0;
        u32      reserved    = 0;
    };

    static_assert(sizeof(FileHeader) == 448 && std::is_trivially_copyable_v<FileHeader>);
    static_assert(sizeof(FileSection) == 48 && std::is_trivially_copyable_v<FileSection>);

    /** @brief Section of an opened file. The data belongs to the buffer passed to `unpack_file`. */
    struct LoadedSection {
        StringId         name;
        u32              version = 0;
        Span<const byte> data;
    };

    /** @brief Check the header. Return VersionMismatch for a newer game or an unknown format. */
    [[nodiscard]] Status check_header(const FileHeader& header, u32 game_version) noexcept;

    /** @brief Builds a file in memory. Reserves the header and all entries first. */
    class FilePacker {
    public:
        /** @brief The buffers keep their memory between saves. The workspace holds one compressed block at a time. */
        FilePacker(SaveBuffer& file, SaveBuffer& workspace) noexcept
            : m_file(file),
              m_workspace(workspace) {}

        Status begin(u32 section_count) noexcept;
        Status add_section(StringId name, u32 version, Span<const byte> data) noexcept;

        /** @brief Complete the header and all checksums. */
        void finish(FileHeader header) noexcept;

    private:
        SaveBuffer& m_file;
        SaveBuffer& m_workspace;
        u32         m_capacity = 0;
        u32         m_count    = 0;
    };

    /** @brief Check a whole file and decompress its sections. */
    [[nodiscard]] Status unpack_file(
        Span<const byte>      file,
        u32                   game_version,
        FileHeader&           out_header,
        SaveBuffer&           data,
        Array<LoadedSection>& sections
    ) noexcept;

} // namespace wmoge::save::detail
