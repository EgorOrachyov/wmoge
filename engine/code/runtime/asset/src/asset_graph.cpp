// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "asset_graph_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/asset/package_format.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <bit>

namespace wmoge::asset::detail {

    namespace {

        /** @brief Whether a range lies inside a table. */
        [[nodiscard]] constexpr bool is_inside(u32 first, u32 count, usize size) noexcept {
            return first <= size && count <= size - first;
        }

        /** @brief Whether the blocks follow each other inside the package and have the expected sizes. */
        [[nodiscard]] bool are_blocks_valid(Span<const ManifestBlock> blocks, u64 package_size, u32 size) noexcept {
            u64 end   = blocks.empty() ? 0 : blocks.front().offset;
            u64 total = 0;
            for (const ManifestBlock& block : blocks) {
                const bool is_last = &block == &blocks.back();
                if (block.offset != end || block.offset > package_size
                    || block.stored_size > package_size - block.offset || !block.original_size
                    || block.original_size > PACKAGE_BLOCK_SIZE
                    || (!is_last && block.original_size != PACKAGE_BLOCK_SIZE)) {
                    return false;
                }

                end += block.stored_size;
                total += block.original_size;
            }

            return total == size;
        }

    } // namespace

    Status AssetGraph::initialize(const Manifest& manifest) noexcept {
        m_assets       = manifest.assets.view();
        m_dependencies = manifest.dependencies.view();
        m_pieces       = manifest.pieces.view();
        m_blocks       = manifest.blocks.view();
        m_names        = manifest.names.view();
        if (!are_pieces_valid(manifest) || !are_assets_valid()) {
            WG_LOG_ERROR(LOG_ASSET, "The asset manifest is inconsistent");
            return StatusCode::CorruptData;
        }

        WG_TRY(collect_dependents());
        return check_cycles();
    }

    AssetId AssetGraph::get_id(u32 asset) const noexcept {
        return AssetId(std::bit_cast<Uuid>(m_assets[asset].id));
    }

    Span<const ManifestDependency> AssetGraph::get_dependencies(u32 asset) const noexcept {
        return m_dependencies.subspan(m_assets[asset].first_dependency, m_assets[asset].dependency_count);
    }

    Span<const u32> AssetGraph::get_dependents(u32 asset) const noexcept {
        const u32 first = m_first_dependents[asset];
        return m_dependents.as_span().subspan(first, m_first_dependents[usize{asset} + 1] - first);
    }

    const ManifestPiece& AssetGraph::get_piece(u32 asset, u32 piece) const noexcept {
        WG_VERIFY(piece < m_assets[asset].piece_count);
        return m_pieces[m_assets[asset].first_piece + piece];
    }

    Span<const ManifestBlock> AssetGraph::get_blocks(const ManifestPiece& piece) const noexcept {
        return m_blocks.subspan(piece.first_block, piece.block_count);
    }

    AssetIndex AssetGraph::find(const Uuid& id) const noexcept {
        const auto key = std::bit_cast<std::array<u8, 16>>(id);
        const auto it  = std::ranges::lower_bound(m_assets, key, {}, &ManifestAsset::id);
        return it != m_assets.end() && it->id == key ? static_cast<AssetIndex>(it - m_assets.begin())
                                                     : AssetIndex::Invalid;
    }

    AssetIndex AssetGraph::find(StringId name) const noexcept {
        const auto it = std::ranges::lower_bound(m_names, name, {}, &ManifestName::name);
        return it != m_names.end() && it->name == name ? static_cast<AssetIndex>(it->asset) : AssetIndex::Invalid;
    }

    bool AssetGraph::are_pieces_valid(const Manifest& manifest) const noexcept {
        const Span<const ManifestPackage> packages = manifest.packages.view();
        return std::ranges::all_of(m_pieces, [&](const ManifestPiece& piece) {
            return piece.size && piece.package < packages.size()
                   && is_inside(piece.first_block, piece.block_count, m_blocks.size())
                   && are_blocks_valid(get_blocks(piece), packages[piece.package].size, piece.size);
        });
    }

    bool AssetGraph::are_assets_valid() const noexcept {
        if (m_assets.size() >= to_index(AssetIndex::Invalid)) {
            return false;
        }

        for (usize i = 0; i < m_assets.size(); ++i) {
            const ManifestAsset& asset = m_assets[i];
            if ((i && m_assets[i - 1].id >= asset.id) || !asset.piece_count
                || !is_inside(asset.first_piece, asset.piece_count, m_pieces.size())
                || !is_inside(asset.first_dependency, asset.dependency_count, m_dependencies.size())) {
                return false;
            }

            // One load reads the description and the base part, so they share a file.
            const Span<const ManifestPiece> pieces = m_pieces.subspan(asset.first_piece, asset.piece_count);
            if (pieces.size() > 1 && pieces[0].package != pieces[1].package) {
                return false;
            }

            const Span<const ManifestDependency> dependencies = get_dependencies(static_cast<u32>(i));
            for (usize k = 0; k < dependencies.size(); ++k) {
                if (dependencies[k].asset >= m_assets.size()
                    || (k && dependencies[k - 1].asset >= dependencies[k].asset)) {
                    return false;
                }
            }
        }

        return std::ranges::is_sorted(m_names, std::ranges::less{}, &ManifestName::name)
               && std::ranges::all_of(m_names, [&](const ManifestName& name) { return name.asset < m_assets.size(); });
    }

    Status AssetGraph::collect_dependents() noexcept {
        const usize count = m_assets.size();
        WG_TRY(m_first_dependents.try_reserve(count + 1, WG_ALLOC_META("asset dependents")));
        m_first_dependents.resize(count + 1);
        for (u32 i = 0; i < count; ++i) {
            for (const ManifestDependency& dependency : get_dependencies(i)) {
                m_first_dependents[usize{dependency.asset} + 1] += dependency.on_demand ? 0 : 1;
            }
        }

        for (usize i = 0; i < count; ++i) {
            m_first_dependents[i + 1] += m_first_dependents[i];
        }

        const usize total = m_first_dependents.back();
        if (!total) {
            return {};
        }

        WG_TRY(m_dependents.try_reserve(total, WG_ALLOC_META("asset dependents")));
        m_dependents.resize(total);

        // Each start serves as the write position and ends up as the start of the next asset.
        for (u32 i = 0; i < count; ++i) {
            for (const ManifestDependency& dependency : get_dependencies(i)) {
                if (!dependency.on_demand) {
                    m_dependents[m_first_dependents[dependency.asset]++] = i;
                }
            }
        }

        for (usize i = count; i > 0; --i) {
            m_first_dependents[i] = m_first_dependents[i - 1];
        }

        m_first_dependents[0] = 0;
        return {};
    }

    Status AssetGraph::check_cycles() const noexcept {
        const usize count = m_assets.size();
        if (!count) {
            return {};
        }

        // Remove assets without open dependencies until none is left. A rest contains a cycle.
        Array<u32> open(m_allocator);
        Array<u32> done(m_allocator);
        WG_TRY(open.try_reserve(count, WG_ALLOC_META("asset cycle check")));
        WG_TRY(done.try_reserve(count, WG_ALLOC_META("asset cycle check")));
        for (u32 i = 0; i < count; ++i) {
            const auto dependencies = get_dependencies(i);
            open.push_back(static_cast<u32>(std::ranges::count(dependencies, false, &ManifestDependency::on_demand)));
            if (!open.back()) {
                done.push_back(i);
            }
        }

        for (usize i = 0; i < done.size(); ++i) {
            for (const u32 dependent : get_dependents(done[i])) {
                if (!--open[dependent]) {
                    done.push_back(dependent);
                }
            }
        }

        if (done.size() != count) {
            WG_LOG_ERROR(LOG_ASSET, "The asset manifest contains a cycle of ordinary references");
            return StatusCode::CorruptData;
        }

        return {};
    }

} // namespace wmoge::asset::detail
