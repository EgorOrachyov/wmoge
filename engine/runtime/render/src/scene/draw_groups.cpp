// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "draw_groups_internal.hpp"
#include "handle_table_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/culling.generated.hpp>

#include <algorithm>
#include <array>

namespace wmoge::render::detail {

    namespace {

        using GpuGroup = shaders::culling::DrawGroup;

        // Same values as in culling.hlsl.
        constexpr u32 GROUP_TRANSPARENT = 1 << 0;
        constexpr u32 GROUP_CUTOUT      = 1 << 1;
        constexpr u32 GROUP_TWO_SIDED   = 1 << 2;
        constexpr u32 GROUP_MIRRORED    = 1 << 3;

    } // namespace

    DrawGroups::DrawGroups(Allocator& allocator, Geometry& geometry, Materials& materials) noexcept
        : m_geometry(geometry),
          m_materials(materials),
          m_lookup(allocator),
          m_sets(allocator),
          m_free_sets(allocator),
          m_groups(allocator),
          m_ranges(allocator),
          m_sorted(allocator),
          m_batches(allocator) {}

    Status DrawGroups::initialize(rhi::Device& device, const RendererSettings& settings) noexcept {
        // Every set has at least one group.
        const u32 count = settings.max_draw_groups;
        WG_TRY(m_lookup.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_sets.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_free_sets.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_groups.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_sorted.try_reserve(count, WG_ALLOC_META("render draw groups")));
        WG_TRY(m_ranges.initialize(count, count));
        WG_TRY(m_batches.try_reserve(
            usize{settings.max_materials} * BATCHES_PER_MATERIAL,
            WG_ALLOC_META("render draw groups")
        ));
        WG_TRY(m_buffers.sets.create(device, "draw sets", u64{count} * sizeof(u32)));
        WG_TRY(m_buffers.groups.create(device, "draw groups", u64{count} * sizeof(GpuGroup)));
        WG_TRY(m_buffers.order.create(device, "draw order", u64{count} * sizeof(u32)));
        m_device = &device;
        m_sets.resize(count);
        m_groups.resize(count);
        for (u32 i = count; i-- > 0;) {
            m_free_sets.push_back(i);
        }

        return StatusCode::Ok;
    }

    Result<u32> DrawGroups::acquire(
        Handle<Mesh>                 mesh,
        Deformation                  deformation,
        bool                         is_mirrored,
        Span<const Handle<Material>> materials
    ) noexcept {
        std::array<u64, MeshData::MAX_SLOTS + 2> text{
            mesh.hash(),
            static_cast<u64>(deformation) | (u64{is_mirrored} << 8)
        };
        for (usize i = 0; i < materials.size(); ++i) {
            text[i + 2] = materials[i].hash();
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

        bool has_transparent = false;
        for (u32 lod = 0; lod < record.lod_count; ++lod) {
            for (u32 i = 0; i < record.lods[lod].submesh_count; ++i) {
                const u32              index    = record.lods[lod].first_submesh + i;
                const SubmeshData&     submesh  = record.submeshes[index];
                const Handle<Material> material = materials[submesh.slot];
                const MaterialTraits&  traits   = m_materials.get(material).traits;
                m_groups[first_group + index]   = {
                    .mesh        = mesh,
                    .material    = material,
                    .lod         = lod,
                    .slot        = submesh.slot,
                    .first_index = submesh.first_index,
                    .index_count = submesh.index_count,
                    .is_mirrored = is_mirrored && !traits.two_sided,
                };
                has_transparent |= traits.is_transparent();
            }
        }

        const u32 set = m_free_sets.back();
        m_free_sets.pop_back();
        m_sets[set] = {
            .mesh            = mesh,
            .key             = key,
            .first_group     = first_group,
            .group_count     = record.submesh_count,
            .instance_count  = 1,
            .has_transparent = has_transparent,
        };
        m_lookup.insert(key, set);
        m_group_count += record.submesh_count;
        ++m_set_count;
        m_is_sorted   = false;
        m_is_uploaded = false;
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
        m_is_sorted   = false;
        m_is_uploaded = false;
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
            const auto get_traits = [&](u32 group) -> const MaterialTraits& {
                return m_materials.get(m_groups[group].material).traits;
            };
            const auto get_key = [&](u32 group) {
                const Handle<Material> material = m_groups[group].material;
                const MaterialTraits&  traits   = get_traits(group);
                return (u64{static_cast<u8>(traits.blend)} << 40) | (u64{traits.two_sided} << 33)
                       | (u64{m_groups[group].is_mirrored} << 32) | get_index(material);
            };
            std::ranges::sort(m_sorted, [&](u32 lhs, u32 rhs) {
                const u64 left  = get_key(lhs);
                const u64 right = get_key(rhs);
                return left != right ? left < right : lhs < rhs;
            });

            static_assert(BlendMode::Opaque < BlendMode::Transparent && BlendMode::Cutout < BlendMode::Transparent);
            static_assert(BlendMode::Transparent < BlendMode::Additive);
            m_opaque_count = 0;
            m_batches.clear();
            while (m_opaque_count < m_sorted.size() && !get_traits(m_sorted[m_opaque_count]).is_transparent()) {
                const DrawGroup& group = m_groups[m_sorted[m_opaque_count]];
                if (m_batches.empty() || m_batches.back().material != group.material
                    || m_batches.back().is_mirrored != group.is_mirrored) {
                    m_batches.push_back(
                        {.material = group.material, .is_mirrored = group.is_mirrored, .first = m_opaque_count}
                    );
                }

                ++m_batches.back().count;
                ++m_opaque_count;
            }

            m_is_sorted = true;
        }

        return m_sorted.as_span();
    }

    Span<const DrawBatch> DrawGroups::get_batches() noexcept {
        static_cast<void>(get_sorted_groups());
        return m_batches.as_span();
    }

    void DrawGroups::destroy_buffers(rhi::Device& device) noexcept {
        for (PersistentBuffer* const buffer : {&m_buffers.sets, &m_buffers.groups, &m_buffers.order}) {
            buffer->destroy(device);
        }
    }

    Optional<u64> DrawGroups::upload(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept {
        m_buffers.sets.import(graph, "draw sets");
        m_buffers.groups.import(graph, "draw groups");
        m_buffers.order.import(graph, "draw order");
        if (m_is_uploaded || m_set_count == 0) {
            return 0;
        }

        // A new group moves others in the order, so everything is written again. This only follows new combinations.
        const Span<const u32> sorted = get_sorted_groups();
        RecordUpload          sets;
        RecordUpload          groups;
        RecordUpload          order;
        if (!sets.initialize(*m_device, m_set_count, sizeof(u32))
            || !groups.initialize(*m_device, static_cast<u32>(sorted.size()), sizeof(GpuGroup))
            || !order.initialize(*m_device, static_cast<u32>(sorted.size()), sizeof(u32))) {
            return {};
        }

        for (u32 i = 0; i < m_sets.size(); ++i) {
            if (m_sets[i].group_count > 0) {
                sets.add(i, m_sets[i].first_group);
            }
        }

        u32 batch = 0;
        for (u32 i = 0; i < sorted.size(); ++i) {
            const DrawGroup&      group  = m_groups[sorted[i]];
            const MaterialTraits& traits = m_materials.get(group.material).traits;
            GpuGroup              entry{
                .mesh        = get_index(group.mesh),
                .lod         = group.lod,
                .slot        = group.slot,
                .first_index = group.first_index,
                .index_count = group.index_count,
                .position    = i,
            };
            if (traits.is_transparent()) {
                entry.flags = GROUP_TRANSPARENT;
            } else {
                batch += i == m_batches[batch].first + m_batches[batch].count ? 1 : 0;
                entry.batch          = batch;
                entry.first_in_batch = m_batches[batch].first;
                entry.end_of_batch   = m_batches[batch].first + m_batches[batch].count;
            }

            entry.flags |= traits.blend == BlendMode::Cutout ? GROUP_CUTOUT : 0;
            entry.flags |= traits.two_sided ? GROUP_TWO_SIDED : 0;
            entry.flags |= group.is_mirrored ? GROUP_MIRRORED : 0;
            groups.add(sorted[i], entry);
            order.add(i, sorted[i]);
        }

        sets.add_copy_pass(graph, "upload draw sets", pipelines, {.buffer = m_buffers.sets, .stride = sizeof(u32)});
        groups.add_copy_pass(
            graph,
            "upload draw groups",
            pipelines,
            {.buffer = m_buffers.groups, .stride = sizeof(GpuGroup)}
        );
        order.add_copy_pass(graph, "upload draw order", pipelines, {.buffer = m_buffers.order, .stride = sizeof(u32)});
        m_is_uploaded = true;
        return sets.get_size() + groups.get_size() + order.get_size();
    }

} // namespace wmoge::render::detail
