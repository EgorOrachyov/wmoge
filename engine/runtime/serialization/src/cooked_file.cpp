// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization/cooked_file.hpp>

#include <wmoge/core/checksum.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/byte_reader.hpp>
#include <wmoge/serialization/byte_writer.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>

namespace wmoge::serialization {

    namespace {

        constexpr u32   COOKED_FILE_MAGIC   = 0x46434757; ///< `WGCF` as text.
        constexpr u32   COOKED_FILE_VERSION = 1;
        constexpr usize HEADER_SIZE         = 32;
        constexpr usize MIN_BLOCK_ALIGNMENT = 8; ///< Required by the header of every block.

        /** @brief Return the first multiple of the alignment behind the header. */
        [[nodiscard]] constexpr usize get_block_offset(usize alignment) noexcept {
            return std::max(HEADER_SIZE, alignment);
        }

        [[nodiscard]] constexpr bool is_block_alignment(usize alignment) noexcept {
            return std::has_single_bit(alignment) && alignment >= MIN_BLOCK_ALIGNMENT
                   && alignment <= COOKED_FILE_ALIGNMENT;
        }

        /** @brief Read the alignment of a block from its header. Return zero if the header is invalid. */
        [[nodiscard]] usize get_block_alignment(Span<const byte> block) noexcept {
            ByteReader reader(block);
            static_cast<void>(reader.read_bytes(offsetof(schema::BlockHeader, size)));
            const u32   size      = reader.read_u32();
            const usize alignment = std::max<usize>(reader.read_u32(), MIN_BLOCK_ALIGNMENT);
            if (block.size() < sizeof(schema::BlockHeader) || size != block.size() || !is_block_alignment(alignment)) {
                return 0;
            }

            return alignment;
        }

    } // namespace

    usize get_cooked_file_size(Span<const byte> block) noexcept {
        const usize alignment = get_block_alignment(block);
        return alignment ? get_block_offset(alignment) + block.size() : 0;
    }

    Status write_cooked_file(Span<const byte> block, Span<byte> destination) noexcept {
        const usize alignment = get_block_alignment(block);
        if (!alignment) {
            return StatusCode::InvalidArgument;
        }

        if (destination.size() < get_cooked_file_size(block)) {
            return StatusCode::OutOfCapacity;
        }

        ByteWriter writer(destination);
        writer.write_u32(COOKED_FILE_MAGIC);
        writer.write_u32(COOKED_FILE_VERSION);
        writer.write_u64(block.size());
        writer.write_u64(alignment);
        writer.write_u64(compute_checksum(block));
        writer.align(alignment);
        writer.write_bytes(block);
        return writer.status();
    }

    Result<Span<byte>> open_cooked_file(Span<byte> memory) noexcept {
        if (reinterpret_cast<uptr>(memory.data()) % COOKED_FILE_ALIGNMENT) {
            return StatusCode::InvalidArgument;
        }

        ByteReader reader(memory);
        const u32  magic     = reader.read_u32();
        const u32  version   = reader.read_u32();
        const u64  size      = reader.read_u64();
        const u64  alignment = reader.read_u64();
        const u64  checksum  = reader.read_u64();
        if (!reader.status() || magic != COOKED_FILE_MAGIC) {
            return StatusCode::CorruptData;
        }

        if (version != COOKED_FILE_VERSION) {
            return StatusCode::VersionMismatch;
        }

        if (!is_block_alignment(alignment) || memory.size() < get_block_offset(alignment)
            || size != memory.size() - get_block_offset(alignment)) {
            return StatusCode::CorruptData;
        }

        const Span<byte> block = memory.subspan(get_block_offset(alignment));
        if (compute_checksum(block) != checksum) {
            return StatusCode::CorruptData;
        }

        return block;
    }

} // namespace wmoge::serialization
