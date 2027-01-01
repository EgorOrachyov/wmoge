// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "draw_groups_internal.hpp"
#include "handle_table_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <array>

namespace wmoge::render::detail {

    DrawGroups::DrawGroups(Allocator& allocator, Geometry& geometry, Materials& materials) noexcept
        : m_geometry(geometry),
          m_materials(materials),
          m_lookup(allocator),
          m_sets(allocator),
          m_free_sets(allocator),
          m_groups(allocator),
          m_ranges(allocator),
          m_sorted(allocator) {}

    Status DrawGroups::initialize(const RendererSettings& settings) noexcept {
        // Every set has at least one group.
        const u32 count = settings.max_draw_groups;
        WG_TRY(m_lookup.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_sets.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_free_sets.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_groups.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_sorted.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_ranges.initialize(count, count));
        m_sets.resize(count);
        m_groups.resize(count);
        for (u32 i = count; i-- > 0;) {
            m_free_sets.push_back(i);
        }

        return StatusCode::Ok;
    }

    Result<u32> DrawGroups::acquire(
        Handle<Mesh>                         mesh,
        Deformation                          deformation,
        Span<const Handle<MaterialInstance>> materials
    ) noexcept {
        std::array<u64, MeshData::MAX_SLOTS + 2> text{mesh.hash(), static_cast<u64>(deformation)};
        for (usize i = 0; i < materials.size(); ++i) {
            text[i + 2] = m_materials.get(materials[i]).material.hash();
        }

        const u64 key = compute_checksum(std::as_bytes(Span<const u64>(text).first(materials.size() + 2)));
        if (const u32* const found = m_lookup.find(key)) {
            WG_VERIFY(m_sets[*found].mesh == mesh);
            ++m_sets[*found].instance_count;
            return *found;
        }

        const MeshRecord& record      = m_geometry.get(mesh);
        const u32         first_group = m_ranges.allocate(record.submesh_count);
        if (first_group == RangeAllocator::NO_RANGE) {
            WG_LOG_ERROR(LOG_RENDER, "Too many combinations of meshes and materials. Raise render.max_draw_groups");
            return StatusCode::OutOfCapacity;
        }

        for (u32 lod = 0; lod < record.lod_count; ++lod) {
            for (u32 i = 0; i < record.lods[lod].submesh_count; ++i) {
                const u32          index      = record.lods[lod].first_submesh + i;
                const MeshSubmesh& submesh    = record.submeshes[index];
                m_groups[first_group + index] = {
                    .mesh        = mesh,
                    .material    = m_materials.get(materials[submesh.slot]).material,
                    .lod         = lod,
                    .slot        = submesh.slot,
                    .first_index = submesh.first_index,
                    .index_count = submesh.index_count,
                };
            }
        }

        const u32 set = m_free_sets.back();
        m_free_sets.pop_back();
        m_sets[set] = {
            .mesh           = mesh,
            .key            = key,
            .first_group    = first_group,
            .group_count    = record.submesh_count,
            .instance_count = 1,
        };
        m_lookup.insert(key, set);
        m_group_count += record.submesh_count;
        ++m_set_count;
        m_is_sorted = false;
        return set;
    }

    void DrawGroups::release(u32 set) noexcept {
        DrawSet& entry = m_sets[set];
        if (--entry.instance_count > 0) {
            return;
        }

        m_ranges.free(entry.first_group, entry.group_count);
        m_lookup.remove(entry.key);
        m_group_count -= entry.group_count;
        --m_set_count;
        entry = {};
        m_free_sets.push_back(set);
        m_is_sorted = false;
    }

    Span<const u32> DrawGroups::get_sorted_groups() noexcept {
        if (!m_is_sorted) {
            m_sorted.clear();
            for (const DrawSet& set : m_sets) {
                for (u32 i = 0; i < set.group_count; ++i) {
                    m_sorted.push_back(set.first_group + i);
                }
            }

            // Depth passes share pipelines between materials with equal traits.
            const auto get_key = [&](u32 group) {
                const Handle<Material> material = m_groups[group].material;
                const MaterialTraits&  traits   = m_materials.get(material).traits;
                return (u64{static_cast<u8>(traits.blend)} << 40) | (u64{traits.two_sided} << 32) | get_index(material);
            };
            std::ranges::sort(m_sorted, [&](u32 lhs, u32 rhs) {
                const u64 left  = get_key(lhs);
                const u64 right = get_key(rhs);
                return left != right ? left < right : lhs < rhs;
            });
            m_is_sorted = true;
        }

        return m_sorted.as_span();
    }

} // namespace wmoge::render::detail
