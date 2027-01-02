// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ddc/cooked_asset.generated.hpp>
#include <wmoge/io/file_system.hpp>

#include <functional>
#include <string>
#include <vector>

namespace wmoge::ddc {

    inline constexpr u32 COOKED_ASSET_VERSION = 2; ///< Version of the file format, also part of cache keys.

    struct AssetDependency {
        asset::AssetId id;
        StringId       type; ///< Full schema name.
        bool           on_demand = false;
    };

    /** @brief Uncompressed result of a processor. */
    struct AssetContent {
        asset::AssetId                 id;
        std::string                    type{};         ///< Full schema name.
        std::vector<byte>              description{};  ///< Cooked block.
        std::vector<std::vector<byte>> parts{};        ///< Base part followed by the levels from coarse to fine.
        std::vector<AssetDependency>   dependencies{}; ///< Every asset that the description references, in any order.
    };

    /**
     * @brief Compress an asset and return the contents of its `.wgcooked` file.
     * Equal input gives equal bytes. Return InvalidArgument for empty or oversized pieces.
     */
    [[nodiscard]] Status build_cooked_file(const AssetContent& content, std::vector<byte>& out_file);

    /** @brief Table of a `.wgcooked` file. The compressed blocks stay in the file. */
    class CookedTable {
    public:
        CookedTable() noexcept = default;

        CookedTable(CookedTable&&) noexcept            = default;
        CookedTable& operator=(CookedTable&&) noexcept = default;
        CookedTable(const CookedTable&)                = delete;
        CookedTable& operator=(const CookedTable&)     = delete;

        /**
         * @brief Read and check the table of a file.
         * Return VersionMismatch for an old format and CorruptData for damage or a wrong size.
         */
        [[nodiscard]] Status read(io::FileSystem& files, StringView path);

        using BlockVisitor = std::function<Status(const CookedBlock& block, Span<const byte> stored_data)>;

        /** @brief Read all blocks in order. Return CorruptData for a wrong checksum or the failure of the visitor. */
        [[nodiscard]] Status visit_blocks(io::FileSystem& files, StringView path, const BlockVisitor& visitor) const;

        /** @brief Read and decompress the description and all parts. */
        [[nodiscard]] Status
        read_pieces(io::FileSystem& files, StringView path, std::vector<std::vector<byte>>& out_pieces) const;

        [[nodiscard]] const CookedAsset& get() const noexcept { return *m_asset; }
        [[nodiscard]] asset::AssetId get_id() const noexcept;

        /** @brief Return the position of the first block in the file. */
        [[nodiscard]] u64 get_data_offset() const noexcept { return m_data_offset; }
        [[nodiscard]] u64 get_file_size() const noexcept { return m_file_size; }

    private:
        struct alignas(64) Chunk {
            byte bytes[64];
        };

        [[nodiscard]] Status read_file(io::FileSystem& files, io::FileHandle file);
        [[nodiscard]] bool is_valid() const noexcept;

    private:
        std::vector<Chunk> m_memory;
        const CookedAsset* m_asset       = nullptr;
        u64                m_data_offset = 0;
        u64                m_file_size   = 0;
    };

} // namespace wmoge::ddc
