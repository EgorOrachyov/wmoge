// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::asset::detail {

    [[nodiscard]] constexpr u32 to_index(AssetIndex asset) noexcept {
        return static_cast<u32>(asset);
    }

    /** @brief Checked view of a manifest with fast lookups in both directions. */
    class AssetGraph {
    public:
        explicit AssetGraph(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_first_dependents(allocator),
              m_dependents(allocator) {}

        /** @brief Return CorruptData if any index, order or size is wrong or if ordinary references form a cycle. */
        [[nodiscard]] Status initialize(const Manifest& manifest) noexcept;

        [[nodiscard]] u32 get_asset_count() const noexcept { return static_cast<u32>(m_assets.size()); }
        [[nodiscard]] usize get_dependency_count() const noexcept { return m_dependencies.size(); }
        [[nodiscard]] const ManifestAsset& get_asset(u32 asset) const noexcept { return m_assets[asset]; }
        [[nodiscard]] AssetId get_id(u32 asset) const noexcept;

        [[nodiscard]] Span<const ManifestDependency> get_dependencies(u32 asset) const noexcept;

        /** @brief Return the assets that load this one automatically. */
        [[nodiscard]] Span<const u32> get_dependents(u32 asset) const noexcept;

        /** @brief Return the description, base part or a level. */
        [[nodiscard]] const ManifestPiece& get_piece(u32 asset, u32 piece) const noexcept;
        [[nodiscard]] Span<const ManifestBlock> get_blocks(const ManifestPiece& piece) const noexcept;

        [[nodiscard]] AssetIndex find(const Uuid& id) const noexcept;
        [[nodiscard]] AssetIndex find(StringId name) const noexcept;

    private:
        [[nodiscard]] bool are_pieces_valid(const Manifest& manifest) const noexcept;
        [[nodiscard]] bool are_assets_valid() const noexcept;
        [[nodiscard]] Status collect_dependents() noexcept;
        [[nodiscard]] Status check_cycles() const noexcept;

    private:
        Allocator&                     m_allocator;
        Span<const ManifestAsset>      m_assets;
        Span<const ManifestDependency> m_dependencies;
        Span<const ManifestPiece>      m_pieces;
        Span<const ManifestBlock>      m_blocks;
        Span<const ManifestName>       m_names;
        Array<u32>                     m_first_dependents; ///< Start of each asset in `m_dependents` and the end.
        Array<u32>                     m_dependents;
    };

} // namespace wmoge::asset::detail
