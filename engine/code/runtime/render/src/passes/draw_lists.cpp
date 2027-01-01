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

    void DrawLists::report_full(bool is_full) noexcept {
        if (is_full && !m_was_gpu_full) {
            WG_LOG_WARNING(LOG_RENDER, "Some visible objects are missing. Raise render.max_visible_draws");
        }

        m_was_gpu_full = is_full;
    }

    void DrawLists::report_missing([[maybe_unused]] StringView setting) noexcept {
        if (!m_was_full && !m_is_full) {
            WG_LOG_WARNING(LOG_RENDER, "Some visible objects are missing. Raise render.{}", setting);
        }

        m_is_full = true;
    }

    void DrawLists::find_visible(const FrameBuild& frame, Selection selection) noexcept {
        if (selection == Selection::All) {
            const auto count = static_cast<u32>(frame.scene.get_spheres().size());
            for (u32 i = 0; i < count && select(frame, i, selection); ++i) {
            }
        } else {
            for (const u32 instance : frame.scene.get_transparent_instances()) {
                if (!select(frame, instance, selection)) {
                    break;
                }
            }
        }
    }

    bool DrawLists::select(const FrameBuild& frame, u32 instance, Selection selection) noexcept {
        SceneState&           scene  = frame.scene;
        const DrawGroups&     groups = scene.get_groups();
        const Sphere&         sphere = scene.get_spheres()[instance];
        const InstanceRecord& record = scene.get_record(instance);
        if (record.draw_set == DrawGroups::NO_SET || !record.is_uploaded
            || (scene.get_instance(instance).flags & VISIBLE_BIT) == 0 || !math::overlaps(frame.view.frustum, sphere)) {
            return true;
        }

        const MeshRecord& mesh     = *frame.system.geometry.find(record.mesh);
        const f32         distance = math::length(sphere.center - frame.view.position);
        const f32         size     = sphere.radius * frame.view.size_scale / std::max(distance, 1e-3f);
        const u32         lod      = std::max(select_lod(mesh, size), mesh.first_loaded_lod);
        if (lod >= mesh.lod_count) {
            return true; // Nothing is loaded yet.
        }

        const LodRecord& level      = mesh.lods[lod];
        const u32        first      = groups.get_set(record.draw_set).first_group + level.first_submesh;
        bool             has_opaque = false;
        if (level.submesh_count > m_max_items - m_item_count) {
            report_missing("max_visible_draws");
            return false;
        }

        for (u32 group = first; group < first + level.submesh_count; ++group) {
            if (frame.system.materials.get(groups.get_group(group).material).traits.is_transparent()) {
                add_transparent(frame, instance, group, distance);
            } else if (selection == Selection::All) {
                ++m_counts[group];
                ++m_item_count;
                has_opaque = true;
            }
        }

        if (has_opaque) {
            m_visible.push_back({.instance = instance, .lod = lod});
        }

        return true;
    }

    void DrawLists::add_transparent(const FrameBuild& frame, u32 instance, u32 group, f32 distance) noexcept {
        // Smaller keys are drawn first: low priority, then large distance. The subtraction reverses the distance.
        const auto priority = static_cast<u64>(frame.scene.get_instance(instance).sort_priority + 128);
        const u64  key      = (priority << 32) | (0xFFFF'FFFFu - std::bit_cast<u32>(distance));
        if (m_sorted.try_push_back({.instance = instance, .group = group, .sort_key = key}) == nullptr) {
            report_missing("max_transparent_draws");
            return;
        }

        ++m_item_count;
    }

    Status DrawLists::update(const FrameBuild& frame, Selection selection) noexcept {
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

        find_visible(frame, selection);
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
            const LodRecord& lod = frame.system.geometry.find(group.mesh)->lods[group.lod];
            return {
                .instance        = instance,
                .material        = scene.get_slot(scene.get_instance(instance).first_slot + group.slot),
                .first_vertex    = lod.first_vertex,
                .first_attribute = lod.first_attribute,
            };
        };

        const auto get_first_index = [&](const DrawGroup& group) {
            return frame.system.geometry.find(group.mesh)->lods[group.lod].first_index + group.first_index;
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
                    .first_index    = get_first_index(entry),
                    .index_count    = entry.index_count,
                    .first_item     = position,
                    .instance_count = count,
                });
                position += count;
            }
        }

        for (const VisibleInstance& visible : m_visible) {
            const InstanceRecord& record = scene.get_record(visible.instance);
            const LodRecord&      lod    = frame.system.geometry.find(record.mesh)->lods[visible.lod];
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
                .first_index    = get_first_index(entry),
                .index_count    = entry.index_count,
                .first_item     = position++,
                .instance_count = 1,
            });
        }

        return StatusCode::Ok;
    }

    void ViewDraws::read(rdg::PassBuilder& pass) const {
        if (item_buffer) {
            pass.read(item_buffer, rhi::ShaderStage::Vertex);
        }

        for (const rdg::BufferRef buffer : {arguments, command_counts}) {
            if (buffer) {
                pass.read_indirect(buffer);
            }
        }
    }

    u64 DrawLists::count_triangles() const noexcept {
        u64 count = 0;
        for (const Span<const DrawCommand> draws : {m_opaque.as_span(), m_transparent.as_span()}) {
            for (const DrawCommand& draw : draws) {
                count += u64{draw.index_count} / 3 * draw.instance_count;
            }
        }

        return count;
    }

    namespace {

        /** @brief Record draws with the pipeline that `get_pipeline(Handle<Material>)` returns. */
        template<typename Function>
        void record_all(
            rdg::PassContext&           context,
            const RenderSystemState&    system,
            const ViewDraws&            draws,
            const shaders::scene::Set1& common,
            Function&&                  get_pipeline
        ) noexcept {
            // All material passes declare the same bindings, so both sets stay bound when the pipeline changes.
            static_assert(sizeof(shaders::depth_vs_ps::Set2) == sizeof(shader::BufferRange));
            shaders::depth_vs_ps::Set2 resources{.draws = draws.items};
            if (draws.item_buffer) {
                resources.draws = {.buffer = context.get_buffer(draws.item_buffer)};
            }

            rhi::CommandBuffer& commands = context.get_command_buffer();
            commands.bind_index_buffer(
                system.geometry.get_buffer(GeometryStream::Indices).handle,
                0,
                rhi::IndexFormat::Uint32
            );

            rhi::GraphicsPipelineHandle bound;
            const auto                  bind = [&](Handle<Material> material) {
                const rhi::GraphicsPipelineHandle pipeline = get_pipeline(material);
                if (pipeline && pipeline != bound) {
                    const bool is_first = !bound;
                    commands.bind_pipeline(pipeline);
                    bound = pipeline;
                    if (is_first) {
                        commands.bind_resources(1, common.get_bindings());
                        commands.bind_resources(2, resources.get_bindings());
                    }
                }

                return static_cast<bool>(pipeline); // Otherwise, the material does not support this pass.
            };

            constexpr u64           STRIDE = sizeof(rhi::DrawIndexedArguments);
            const rhi::BufferHandle arguments =
                draws.arguments ? context.get_buffer(draws.arguments) : rhi::BufferHandle();
            for (usize i = 0; i < draws.batches.size(); ++i) {
                const DrawBatch& batch = draws.batches[i];
                if (bind(batch.material)) {
                    commands.draw_indexed_indirect({
                        .arguments    = arguments,
                        .offset       = batch.first * STRIDE,
                        .draw_count   = batch.count,
                        .count        = context.get_buffer(draws.command_counts),
                        .count_offset = i * sizeof(u32),
                    });
                }
            }

            for (usize i = 0; i < draws.commands.size();) {
                const DrawCommand& draw  = draws.commands[i];
                usize              count = 1;
                if (!arguments) {
                    if (bind(draw.material)) {
                        commands
                            .draw_indexed(draw.index_count, draw.instance_count, draw.first_index, 0, draw.first_item);
                    }
                } else {
                    while (i + count < draws.commands.size() && draws.commands[i + count].material == draw.material) {
                        ++count;
                    }

                    if (bind(draw.material)) {
                        commands.draw_indexed_indirect(
                            {.arguments = arguments, .offset = i * STRIDE, .draw_count = static_cast<u32>(count)}
                        );
                    }
                }

                i += count;
            }
        }

    } // namespace

    void record_draws(
        rdg::PassContext&           context,
        const RenderSystemState&    system,
        const ViewDraws&            draws,
        DrawPass                    pass,
        const shaders::scene::Set1& common
    ) noexcept {
        record_all(context, system, draws, common, [&](Handle<Material> handle) {
            const MaterialRecord& material = system.materials.get(handle);
            switch (pass) {
                case DrawPass::GBuffer:
                    return material.gbuffer;
                case DrawPass::Forward:
                    return material.forward;
                case DrawPass::Transparent:
                    return material.transparent;
                case DrawPass::Depth:
                    break;
            }

            const bool  is_cutout = material.traits.blend == BlendMode::Cutout;
            const auto& pipelines = is_cutout ? system.pipelines.depth_cutout : system.pipelines.depth_opaque;
            return pipelines[material.traits.two_sided ? 1 : 0];
        });
    }

    void record_draws(
        rdg::PassContext&           context,
        const RenderSystemState&    system,
        const ViewDraws&            draws,
        rhi::GraphicsPipelineHandle pipeline,
        const shaders::scene::Set1& common
    ) noexcept {
        record_all(context, system, draws, common, [&](Handle<Material>) { return pipeline; });
    }

    rdg::TextureRef add_transparent_pass(
        const FrameBuild& frame,
        const ViewDraws&  draws,
        rdg::TextureRef   depth,
        rdg::TextureRef   light
    ) noexcept {
        if (draws.is_empty()) {
            return frame.system.textures.get_black();
        }

        const rdg::TextureRef reactive = frame.create_image("reactive mask", REACTIVE_FORMAT);
        add_draw_pass(frame, "transparent", draws, DrawPass::Transparent, [&](rdg::PassBuilder& pass) {
            pass.render_target(0, light, rhi::LoadOp::Load);
            pass.render_target(1, reactive, rhi::LoadOp::Clear);
            pass.depth_target(depth, rdg::DepthAccess::ReadOnly, rhi::LoadOp::Load);
        });
        return reactive;
    }

} // namespace wmoge::render::detail
