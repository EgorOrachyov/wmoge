// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/ddc/cooked_file.hpp>

#include <wmoge/asset/package_format.hpp>
#include <wmoge/compression/compression.hpp>
#include <wmoge/compression/high_compression.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/ddc/cooked_asset_source.generated.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/byte_reader.hpp>
#include <wmoge/serialization/byte_writer.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <limits>

namespace wmoge::ddc {

    namespace {

        constexpr u32   MAGIC       = 0x41434757; ///< `WGCA` as text.
        constexpr usize HEADER_SIZE = serialization::COOKED_FILE_ALIGNMENT;
        constexpr u64   MAX_TABLE   = u64{64} << 20;

        [[nodiscard]] constexpr usize align_size(usize size) noexcept {
            return (size + HEADER_SIZE - 1) / HEADER_SIZE * HEADER_SIZE;
        }

        /** @brief Compress one piece block by block and append it to the data. */
        [[nodiscard]] Status add_piece(Span<const byte> piece, CookedAssetSource& table, std::vector<byte>& data) {
            if (piece.empty() || piece.size() > std::numeric_limits<u32>::max()) {
                return StatusCode::InvalidArgument;
            }

            constexpr auto                codec     = compression::Codec::Lz4;
            const usize                   workspace = compression::get_high_workspace_size(codec);
            std::vector<std::max_align_t> scratch(workspace / sizeof(std::max_align_t) + 1);
            std::vector<byte>             packed(asset::PACKAGE_BLOCK_SIZE);
            u32                           block_count = 0;
            for (usize offset = 0; offset < piece.size(); offset += asset::PACKAGE_BLOCK_SIZE) {
                const auto source = piece.subspan(offset, std::min(piece.size() - offset, asset::PACKAGE_BLOCK_SIZE));

                // Data that does not shrink is stored as it is.
                const Result<usize> size = compression::compress_high(
                    codec,
                    source,
                    Span<byte>(packed).first(source.size() - 1),
                    std::as_writable_bytes(Span<std::max_align_t>(scratch))
                );
                if (!size && size.status() != StatusCode::OutOfCapacity) {
                    return size.status();
                }

                const Span<const byte> stored = size ? Span<const byte>(packed).first(size.value()) : source;
                data.insert(data.end(), stored.begin(), stored.end());
                table.blocks.push_back({
                    .checksum      = compute_checksum(stored),
                    .stored_size   = static_cast<u32>(stored.size()),
                    .original_size = static_cast<u32>(source.size()),
                    .codec         = static_cast<u8>(size ? codec : compression::Codec::None),
                });
                ++block_count;
            }

            table.pieces.push_back({.size = static_cast<u32>(piece.size()), .block_count = block_count});
            return {};
        }

    } // namespace

    Status build_cooked_file(const AssetContent& content, std::vector<byte>& out_file) {
        CookedAssetSource table;
        std::vector<byte> data;
        table.id   = std::bit_cast<Fingerprint>(content.id.uuid());
        table.type = content.type;
        WG_TRY(add_piece(content.description, table, data));
        for (const std::vector<byte>& part : content.parts) {
            WG_TRY(add_piece(part, table, data));
        }

        for (const AssetDependency& dependency : content.dependencies) {
            table.dependencies.push_back(
                {.type      = dependency.type.hash(),
                 .id        = std::bit_cast<Fingerprint>(dependency.id.uuid()),
                 .on_demand = dependency.on_demand}
            );
        }

        std::ranges::sort(table.dependencies, {}, &CookedDependency::id);

        std::vector<byte>                block;
        serialization_tools::Diagnostics diagnostics;
        if (!serialization_tools::cook_object(reflection::ObjectView(table), {}, block, diagnostics)) {
            return StatusCode::InvalidArgument;
        }

        const usize table_size  = serialization::get_cooked_file_size(block);
        const usize data_offset = HEADER_SIZE + align_size(table_size);
        out_file.assign(data_offset + data.size(), byte{});
        serialization::ByteWriter writer(out_file);
        writer.write_u32(MAGIC);
        writer.write_u32(COOKED_ASSET_VERSION);
        writer.write_u64(table_size);
        writer.write_u64(out_file.size());
        WG_TRY(writer.status());
        WG_TRY(serialization::write_cooked_file(block, Span<byte>(out_file).subspan(HEADER_SIZE, table_size)));
        std::ranges::copy(data, out_file.begin() + static_cast<std::ptrdiff_t>(data_offset));
        return {};
    }

    asset::AssetId CookedTable::get_id() const noexcept {
        return asset::AssetId(std::bit_cast<Uuid>(m_asset->id));
    }

    Status CookedTable::read(io::FileSystem& files, StringView path) {
        m_asset                           = nullptr;
        const Result<io::FileHandle> file = files.open(path);
        WG_TRY(file.status());
        const Status status = read_file(files, file.value());
        files.close(file.value());
        return status;
    }

    Status CookedTable::visit_blocks(io::FileSystem& files, StringView path, const BlockVisitor& visitor) const {
        const Result<io::FileHandle> file = files.open(path);
        WG_TRY(file.status());
        std::vector<byte> buffer;
        Status            status;
        u64               offset = m_data_offset;
        for (const CookedBlock& block : m_asset->blocks) {
            buffer.resize(block.stored_size);
            status = files.read(file.value(), offset, buffer);
            if (status && compute_checksum(buffer) != block.checksum) {
                status = StatusCode::CorruptData;
            }

            if (status) {
                status = visitor(block, buffer);
            }

            if (!status) {
                break;
            }

            offset += block.stored_size;
        }

        files.close(file.value());
        return status;
    }

    Status
    CookedTable::read_pieces(io::FileSystem& files, StringView path, std::vector<std::vector<byte>>& out_pieces) const {
        out_pieces.clear();
        for (const CookedPiece& piece : m_asset->pieces) {
            out_pieces.emplace_back(piece.size);
        }

        usize piece  = 0;
        usize offset = 0;
        return visit_blocks(files, path, [&](const CookedBlock& block, Span<const byte> data) -> Status {
            if (offset == out_pieces[piece].size() && piece + 1 < out_pieces.size()) {
                ++piece;
                offset = 0;
            }

            const Span<byte> target = Span<byte>(out_pieces[piece]).subspan(offset);
            if (block.original_size > target.size()) {
                return StatusCode::CorruptData;
            }

            offset += block.original_size;
            const auto codec = static_cast<compression::Codec>(block.codec);
            return compression::decompress(codec, data, target.first(block.original_size));
        });
    }

    Status CookedTable::read_file(io::FileSystem& files, io::FileHandle file) {
        byte header[HEADER_SIZE];
        m_file_size = files.get_size(file);
        if (m_file_size < HEADER_SIZE) {
            return StatusCode::CorruptData;
        }

        WG_TRY(files.read(file, 0, header));
        serialization::ByteReader reader(header);
        if (reader.read_u32() != MAGIC) {
            return StatusCode::CorruptData;
        }

        if (reader.read_u32() != COOKED_ASSET_VERSION) {
            return StatusCode::VersionMismatch;
        }

        const u64 table_size = reader.read_u64();
        const u64 file_size  = reader.read_u64();
        if (file_size != m_file_size || table_size > MAX_TABLE || table_size > m_file_size - HEADER_SIZE) {
            return StatusCode::CorruptData;
        }

        const auto size = static_cast<usize>(table_size);
        m_data_offset   = HEADER_SIZE + align_size(size);
        m_memory.resize(align_size(size) / sizeof(Chunk));
        const Span<byte> memory = std::as_writable_bytes(Span<Chunk>(m_memory)).first(size);
        WG_TRY(files.read(file, HEADER_SIZE, memory));
        const Result<Span<byte>> block = serialization::open_cooked_file(memory);
        WG_TRY(block.status());
        const Result<const CookedAsset*> asset = schema::open_block<CookedAsset>(block.value());
        WG_TRY(asset.status());
        m_asset = asset.value();
        return is_valid() ? StatusCode::Ok : StatusCode::CorruptData;
    }

    bool CookedTable::is_valid() const noexcept {
        u64 end    = m_data_offset;
        u64 blocks = 0;
        for (const CookedBlock& block : m_asset->blocks) {
            end += block.stored_size;
        }

        for (const CookedPiece& piece : m_asset->pieces) {
            blocks += piece.block_count;
        }

        return end == m_file_size && blocks == m_asset->blocks.count && m_asset->pieces.count;
    }

} // namespace wmoge::ddc
