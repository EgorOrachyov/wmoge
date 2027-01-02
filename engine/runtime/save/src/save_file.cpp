// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/compression/compression.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "save_file_internal.hpp"
#include "save_values_internal.hpp"

namespace wmoge::save::detail {

    namespace {

        constexpr auto CODEC = compression::Codec::Lz4;

        u64 get_checksum(const FileHeader& header) noexcept {
            return compute_checksum({reinterpret_cast<const byte*>(&header), offsetof(FileHeader, checksum)});
        }

        u64 get_block_count(u64 size) noexcept {
            return (size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        }

        Status unpack_section(Span<const byte> stored, Span<byte> target) noexcept {
            const u64 block_count = get_block_count(target.size());
            u64       position    = block_count * sizeof(u32);
            for (u64 i = 0; i < block_count; ++i) {
                const u32        size = load<u32>(stored.data() + i * sizeof(u32));
                const Span<byte> block =
                    target.subspan(i * BLOCK_SIZE, std::min<u64>(BLOCK_SIZE, target.size() - i * BLOCK_SIZE));
                if (size > stored.size() - position || size > block.size()) {
                    return StatusCode::CorruptData;
                }

                const Span<const byte> source = stored.subspan(position, size);
                if (size == block.size()) {
                    std::memcpy(block.data(), source.data(), size);
                } else {
                    WG_TRY(compression::decompress(CODEC, source, block));
                }

                position += size;
            }

            return position == stored.size() ? StatusCode::Ok : StatusCode::CorruptData;
        }

    } // namespace

    Status check_header(const FileHeader& header, u32 game_version) noexcept {
        if (header.magic != FILE_MAGIC) {
            return StatusCode::CorruptData;
        }

        if (header.format_version != FORMAT_VERSION) {
            return StatusCode::VersionMismatch;
        }

        if (header.checksum != get_checksum(header) || header.section_count > MAX_SECTIONS) {
            return StatusCode::CorruptData;
        }

        return header.game_version > game_version ? StatusCode::VersionMismatch : StatusCode::Ok;
    }

    Status FilePacker::begin(u32 section_count) noexcept {
        m_capacity = section_count;
        m_count    = 0;
        m_file.clear();
        return m_file.grow(sizeof(FileHeader) + usize{section_count} * sizeof(FileSection)) ? StatusCode::Ok
                                                                                            : StatusCode::OutOfMemory;
    }

    Status FilePacker::add_section(StringId name, u32 version, Span<const byte> data) noexcept {
        WG_VERIFY(m_count < m_capacity);
        const Result<usize> max_size = compression::get_max_compressed_size(CODEC, BLOCK_SIZE);
        WG_TRY(max_size.status());

        const usize workspace_size = compression::get_workspace_size(CODEC);
        m_workspace.clear();
        byte* const workspace   = m_workspace.grow(workspace_size);
        const usize start       = m_file.size();
        const u64   block_count = get_block_count(data.size());
        if (!workspace || (block_count && !m_file.grow(block_count * sizeof(u32)))) {
            return StatusCode::OutOfMemory;
        }

        for (u64 i = 0; i < block_count; ++i) {
            const Span<const byte> block =
                data.subspan(i * BLOCK_SIZE, std::min<u64>(BLOCK_SIZE, data.size() - i * BLOCK_SIZE));
            const usize begin  = m_file.size();
            byte* const target = m_file.grow(max_size.value());
            if (!target) {
                return StatusCode::OutOfMemory;
            }

            const Result<usize> compressed =
                compression::compress(CODEC, block, {target, max_size.value()}, {workspace, workspace_size});
            WG_TRY(compressed.status());
            usize size = compressed.value();
            if (size >= block.size()) {
                size = block.size();
                std::memcpy(target, block.data(), size);
            }

            m_file.truncate(begin + size);
            store(m_file.bytes().data() + start + i * sizeof(u32), static_cast<u32>(size));
        }

        const Span<const byte> stored = m_file.bytes().subspan(start);
        store(
            m_file.bytes().data() + sizeof(FileHeader) + usize{m_count++} * sizeof(FileSection),
            FileSection{
                .name        = name,
                .offset      = start,
                .stored_size = stored.size(),
                .size        = data.size(),
                .checksum    = compute_checksum(stored),
                .version     = version,
            }
        );
        return m_file.size() > MAX_FILE_SIZE ? StatusCode::Overflow : StatusCode::Ok;
    }

    void FilePacker::finish(FileHeader header) noexcept {
        WG_VERIFY(m_count == m_capacity);
        const Span<const byte> sections =
            m_file.bytes().subspan(sizeof(FileHeader), usize{m_count} * sizeof(FileSection));
        header.section_count     = m_count;
        header.file_size         = m_file.size();
        header.sections_checksum = compute_checksum(sections);
        header.checksum          = get_checksum(header);
        store(m_file.bytes().data(), header);
    }

    Status unpack_file(
        Span<const byte>      file,
        u32                   game_version,
        FileHeader&           out_header,
        SaveBuffer&           data,
        Array<LoadedSection>& sections
    ) noexcept {
        if (file.size() < sizeof(FileHeader)) {
            return StatusCode::CorruptData;
        }

        const auto header = load<FileHeader>(file.data());
        WG_TRY(check_header(header, game_version));

        const usize list_size = usize{header.section_count} * sizeof(FileSection);
        if (header.file_size != file.size() || list_size > file.size() - sizeof(FileHeader)
            || header.sections_checksum != compute_checksum(file.subspan(sizeof(FileHeader), list_size))) {
            return StatusCode::CorruptData;
        }

        const auto get_section = [&](u32 index) {
            return load<FileSection>(file.data() + sizeof(FileHeader) + usize{index} * sizeof(FileSection));
        };

        u64 total_size = 0;
        for (u32 i = 0; i < header.section_count; ++i) {
            const FileSection section = get_section(i);
            if (section.offset > file.size() || section.stored_size > file.size() - section.offset
                || section.size > MAX_FILE_SIZE - total_size
                || get_block_count(section.size) * sizeof(u32) > section.stored_size) {
                return StatusCode::CorruptData;
            }

            total_size += section.size;
        }

        sections.clear();
        data.clear();
        WG_TRY(sections.try_reserve(header.section_count, WG_ALLOC_META("sections of a save")));
        WG_TRY(data.reserve(total_size));
        for (u32 i = 0; i < header.section_count; ++i) {
            const FileSection      section = get_section(i);
            const Span<const byte> stored  = file.subspan(section.offset, section.stored_size);
            const Span<byte> target(data.grow(section.size), section.size); // Reserved above, so it stays in place.
            if (section.checksum != compute_checksum(stored)) {
                return StatusCode::CorruptData;
            }

            WG_TRY(unpack_section(stored, target));
            sections.push_back({.name = section.name, .version = section.version, .data = target});
        }

        out_header = header;
        return StatusCode::Ok;
    }

} // namespace wmoge::save::detail
