// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "draw_lists_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/depth_vs_ps.generated.hpp>
#include <wmoge/math/intersection.hpp>

#include <algorithm>
#include <bit>

namespace wmoge::render::detail {

    namespace {

        using shaders::scene::DrawItem;

        constexpr u32 VISIBLE_BIT = static_cast<u32>(InstanceFlag::Visible);

        /** @brief Choose the coarsest LOD that is meant for the size on the screen and already loaded. */
        [[nodiscard]] u32 select_lod(const MeshRecord& mesh, f32 screen_size) noexcept {
            u32 lod = 0;
            while (lod + 1 < mesh.lod_count && screen_size < mesh.lods[lod + 1].screen_size) {
                ++lod;
            }

            return std::max(lod, mesh.first_loaded_lod);
        }

    } // namespace

    DrawLists::DrawLists(Allocator& allocator) noexcept
        : m_visible(allocator),
          m_counts(allocator),
          m_sorted(allocator),
          m_opaque(allocator),
          m_transparent(allocator) {}

    Status DrawLists::initialize(const RendererSettings& settings) noexcept {
        m_max_items = settings.max_visible_draws;
        WG_TRY(m_visible.try_reserve(settings.max_instances, WG_ALLOC_META("render draw lists")));
        WG_TRY(m_counts.try_reserve(settings.max_draw_groups, WG_ALLOC_META("render draw lists")));
        WG_TRY(m_sorted.try_reserve(settings.max_transparent_draws, WG_ALLOC_META("render draw lists")));
        WG_TRY(m_opaque.try_reserve(settings.max_draw_groups, WG_ALLOC_META("render draw lists")));
        WG_TRY(m_transparent.try_reserve(settings.max_transparent_draws, WG_ALLOC_META("render draw lists")));
        m_counts.resize(settings.max_draw_groups);
        return StatusCode::Ok;
    }

    void DrawLists::report_full([[maybe_unused]] StringView setting) noexcept {
        if (!m_was_full && !m_is_full) {
            WG_LOG_WARNING(LOG_RENDER, "Some visible objects are missing. Raise render.{}", setting);
        }

        m_is_full = true;
    }

    void DrawLists::find_visible(const FrameBuild& frame) noexcept {
        SceneState&              scene   = frame.scene;
        const DrawGroups&        groups  = scene.get_groups();
        const Span<const Sphere> spheres = scene.get_spheres();
        for (u32 i = 0; i < spheres.size(); ++i) {
            const InstanceRecord& record = scene.get_record(i);
            if (record.draw_set == DrawGroups::NO_SET || !record.is_uploaded
                || (scene.get_instance(i).flags & VISIBLE_BIT) == 0
                || !math::overlaps(frame.view.frustum, spheres[i])) {
                continue;
            }

            const MeshRecord& mesh     = *frame.system.geometry.find(record.mesh);
            const f32         distance = math::length(spheres[i].center - frame.view.position);
            const f32         size     = spheres[i].radius * frame.view.size_scale / std::max(distance, 1e-3f);
            const u32         lod      = select_lod(mesh, size);
            if (lod >= mesh.lod_count) {
                continue; // Nothing is loaded yet.
            }

            const MeshLod& level      = mesh.lods[lod];
            const u32      first      = groups.get_set(record.draw_set).first_group + level.first_submesh;
            bool           has_opaque = false;
            if (level.submesh_count > m_max_items - m_item_count) {
                report_full("max_visible_draws");
                break;
            }

            for (u32 group = first; group < first + level.submesh_count; ++group) {
                if (frame.system.materials.get(groups.get_group(group).material).traits.is_transparent()) {
                    add_transparent(frame, i, group, distance);
                } else {
                    ++m_counts[group];
                    ++m_item_count;
                    has_opaque = true;
                }
            }

            if (has_opaque) {
                m_visible.push_back({.instance = i, .lod = lod});
            }
        }
    }

    void DrawLists::add_transparent(const FrameBuild& frame, u32 instance, u32 group, f32 distance) noexcept {
        // Smaller keys are drawn first: low priority, then large distance. The subtraction reverses the distance.
        const auto priority = static_cast<u64>(frame.scene.get_instance(instance).sort_priority + 128);
        const u64  key      = (priority << 32) | (0xFFFF'FFFFu - std::bit_cast<u32>(distance));
        if (m_sorted.try_push_back({.instance = instance, .group = group, .sort_key = key}) == nullptr) {
            report_full("max_transparent_draws");
            return;
        }

        ++m_item_count;
    }

    Status DrawLists::update(const FrameBuild& frame) noexcept {
        WG_PROFILE_SCOPE("DrawLists::update");
        SceneState&           scene         = frame.scene;
        DrawGroups&           groups        = scene.get_groups();
        const Span<const u32> sorted_groups = groups.get_sorted_groups();
        m_visible.clear();
        m_sorted.clear();
        m_opaque.clear();
        m_transparent.clear();
        m_items      = {};
        m_item_count = 0;
        m_is_full    = false;
        for (const u32 group : sorted_groups) {
            m_counts[group] = 0;
        }

        find_visible(frame);
        m_was_full = m_is_full;
        if (m_item_count == 0) {
            return StatusCode::Ok;
        }

        const auto memory = frame.system.device.allocate_frame_data(u64{m_item_count} * sizeof(DrawItem));
        WG_TRY(memory.status());
        m_items = {
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = memory.value().data.size(),
        };
        auto* const items     = reinterpret_cast<DrawItem*>(memory.value().data.data());
        const auto  make_item = [&](u32 instance, const DrawGroup& group) -> DrawItem {
            const MeshLod& lod = frame.system.geometry.find(group.mesh)->lods[group.lod];
            return {
                .instance        = instance,
                .material        = scene.get_slot(scene.get_instance(instance).first_slot + group.slot),
                .first_vertex    = lod.first_vertex,
                .first_attribute = lod.first_attribute,
            };
        };

        // Turn the counts into the start of each group, then place every instance.
        u32 position = 0;
        for (const u32 group : sorted_groups) {
            const u32 count = m_counts[group];
            m_counts[group] = position;
            if (count > 0) {
                const DrawGroup& entry = groups.get_group(group);
                m_opaque.push_back({
                    .material       = entry.material,
                    .first_index    = entry.first_index,
                    .index_count    = entry.index_count,
                    .first_item     = position,
                    .instance_count = count,
                });
                position += count;
            }
        }

        for (const VisibleInstance& visible : m_visible) {
            const InstanceRecord& record = scene.get_record(visible.instance);
            const MeshLod&        lod    = frame.system.geometry.find(record.mesh)->lods[visible.lod];
            const u32             first  = groups.get_set(record.draw_set).first_group + lod.first_submesh;
            for (u32 group = first; group < first + lod.submesh_count; ++group) {
                const DrawGroup& entry = groups.get_group(group);
                if (!frame.system.materials.get(entry.material).traits.is_transparent()) {
                    items[m_counts[group]++] = make_item(visible.instance, entry);
                }
            }
        }

        std::ranges::sort(m_sorted, [](const TransparentDraw& lhs, const TransparentDraw& rhs) {
            return lhs.sort_key != rhs.sort_key ? lhs.sort_key < rhs.sort_key : lhs.group < rhs.group;
        });
        for (const TransparentDraw& draw : m_sorted) {
            const DrawGroup& entry = groups.get_group(draw.group);
            items[position]        = make_item(draw.instance, entry);
            m_transparent.push_back({
                .material       = entry.material,
                .first_index    = entry.first_index,
                .index_count    = entry.index_count,
                .first_item     = position++,
                .instance_count = 1,
            });
        }

        return StatusCode::Ok;
    }

    void record_draws(
        rhi::CommandBuffer&         commands,
        const RenderSystemState&    system,
        Span<const DrawCommand>     draws,
        DrawPass                    pass,
        const shaders::scene::Set1& common,
        const shader::BufferRange&  items
    ) noexcept {
        const auto get_pipeline = [&](const MaterialRecord& material) {
            switch (pass) {
                case DrawPass::Forward:
                    return material.forward;
                case DrawPass::Transparent:
                    return material.transparent;
                case DrawPass::Depth:
                    break;
            }

            const auto& pipelines = material.traits.blend == BlendMode::Cutout ? system.pipelines.depth_cutout
                                                                               : system.pipelines.depth_opaque;
            return pipelines[material.traits.two_sided ? 1 : 0];
        };

        // All material passes declare the same bindings, so both sets stay bound when the pipeline changes.
        static_assert(sizeof(shaders::depth_vs_ps::Set2) == sizeof(shader::BufferRange));
        const shaders::depth_vs_ps::Set2 resources{.draws = items};
        commands
            .bind_index_buffer(system.geometry.get_buffer(GeometryStream::Indices).handle, 0, rhi::IndexFormat::Uint32);
        rhi::GraphicsPipelineHandle bound;
        for (const DrawCommand& draw : draws) {
            const rhi::GraphicsPipelineHandle pipeline = get_pipeline(system.materials.get(draw.material));
            if (!pipeline) {
                continue; // The material does not support this pass.
            }

            if (pipeline != bound) {
                const bool is_first = !bound;
                commands.bind_pipeline(pipeline);
                bound = pipeline;
                if (is_first) {
                    commands.bind_resources(1, common.get_bindings());
                    commands.bind_resources(2, resources.get_bindings());
                }
            }

            commands.draw_indexed(draw.index_count, draw.instance_count, draw.first_index, 0, draw.first_item);
        }
    }

} // namespace wmoge::render::detail
