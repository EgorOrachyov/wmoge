// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/ddc/manifest_builder.hpp>

#include <wmoge/asset/package_format.hpp>
#include <wmoge/core/format.hpp>

#include <algorithm>
#include <bit>
#include <map>

namespace wmoge::ddc {

    namespace {

        [[nodiscard]] StringId get_type(const CookedTable& table) noexcept {
            const Span<const char> type = table.get().type.view();
            return StringId::from_string({type.data(), type.size()});
        }

        void add_pieces(const CookedTable& table, u32 package, u64 offset, asset::ManifestSource& manifest) {
            u32 first_block = static_cast<u32>(manifest.blocks.size());
            for (const CookedPiece& piece : table.get().pieces) {
                manifest.pieces.push_back(
                    {.package     = package,
                     .first_block = first_block,
                     .block_count = piece.block_count,
                     .size        = piece.size}
                );
                first_block += piece.block_count;
            }

            for (const CookedBlock& block : table.get().blocks) {
                manifest.blocks.push_back(
                    {.offset        = offset,
                     .checksum      = block.checksum,
                     .stored_size   = block.stored_size,
                     .original_size = block.original_size,
                     .codec         = block.codec}
                );
                offset += block.stored_size;
            }
        }

    } // namespace

    bool build_manifest(
        std::vector<CookedEntry>&         entries,
        const std::vector<PublicName>&    names,
        ManifestLayout                    layout,
        asset::ManifestSource&            out_manifest,
        serialization_tools::Diagnostics& diagnostics
    ) {
        const usize                   problem_count = diagnostics.items.size();
        std::map<asset::AssetId, u32> indices;
        const auto                    report = [&](std::string message) { diagnostics.add(0, {}, std::move(message)); };
        out_manifest                         = {};
        std::ranges::sort(entries, {}, [](const CookedEntry& entry) { return entry.table.get_id(); });
        for (u32 i = 0; i < entries.size(); ++i) {
            if (!indices.emplace(entries[i].table.get_id(), i).second) {
                report(fmt::format("asset {} was added twice", entries[i].table.get_id().uuid()));
            }
        }

        u64 package_size = asset::PACKAGE_HEADER_SIZE;
        for (u32 i = 0; i < entries.size(); ++i) {
            const CookedTable&         table = entries[i].table;
            const Span<const char>     type  = table.get().type.view();
            asset::ManifestAssetSource asset;
            asset.id               = table.get().id;
            asset.type             = std::string(type.begin(), type.end());
            asset.first_piece      = static_cast<u32>(out_manifest.pieces.size());
            asset.piece_count      = table.get().pieces.count;
            asset.first_dependency = static_cast<u32>(out_manifest.dependencies.size());
            asset.dependency_count = table.get().dependencies.count;
            if (layout == ManifestLayout::LooseFiles) {
                out_manifest.packages.push_back({.file = entries[i].path, .size = table.get_file_size()});
                add_pieces(table, i, table.get_data_offset(), out_manifest);
            } else {
                add_pieces(table, 0, package_size, out_manifest);
                package_size += table.get_file_size() - table.get_data_offset();
            }

            // References are sorted by ID and so are the assets, which keeps the indices sorted.
            for (const CookedDependency& dependency : table.get().dependencies) {
                const asset::AssetId id(std::bit_cast<Uuid>(dependency.id));
                const auto           it = indices.find(id);
                if (it == indices.end()) {
                    report(fmt::format("asset {} needs {}, which is missing", table.get_id().uuid(), id.uuid()));
                } else if (get_type(entries[it->second].table).hash() != dependency.type) {
                    report(fmt::format("asset {} expects another type of {}", table.get_id().uuid(), id.uuid()));
                } else {
                    out_manifest.dependencies.push_back({.asset = it->second, .on_demand = dependency.on_demand});
                }
            }

            out_manifest.assets.push_back(std::move(asset));
        }

        if (layout == ManifestLayout::OnePackage) {
            out_manifest.packages.push_back({.size = package_size});
        }

        for (const PublicName& name : names) {
            const auto it = indices.find(name.asset);
            if (it == indices.end()) {
                report(fmt::format("the name '{}' belongs to {}, which is missing", name.name, name.asset.uuid()));
                continue;
            }

            for (const asset::ManifestNameSource& other : out_manifest.names) {
                if (StringId::from_string(other.name) == StringId::from_string(name.name)) {
                    report(
                        fmt::format("the names '{}' and '{}' are equal or have the same hash", other.name, name.name)
                    );
                }
            }

            out_manifest.names.push_back({.name = name.name, .asset = it->second});
        }

        std::ranges::sort(out_manifest.names, {}, [](const asset::ManifestNameSource& item) {
            return StringId::from_string(item.name);
        });
        return diagnostics.items.size() == problem_count;
    }

} // namespace wmoge::ddc
