// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "visibility_pass_internal.hpp"

#include "../log_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/cull_cs.generated.hpp>
#include <wmoge/engine/shaders/depth_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/draw_lists_cs.generated.hpp>
#include <wmoge/engine/shaders/occluders_cs.generated.hpp>
#include <wmoge/engine/shaders/transparent_cull_cs.generated.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::render::detail {

    namespace {

        namespace occluder_shader    = shaders::occluders_cs;
        namespace cull_shader        = shaders::cull_cs;
        namespace list_shader        = shaders::draw_lists_cs;
        namespace transparent_shader = shaders::transparent_cull_cs;

        using shaders::culling::CullView;
        using shaders::culling::DrawIndexedCommand;
        using shaders::culling::VisibleInstance;
        using shaders::scene::DrawItem;

        static_assert(sizeof(DrawIndexedCommand) == sizeof(rhi::DrawIndexedArguments));

        WG_TWEAKABLE(bool, IS_OCCLUSION_ENABLED, true);
        WG_TWEAKABLE(f32, OCCLUDER_MIN_SIZE, 0.05f, 0.0f, 1.0f);

        constexpr u32 GROUP_SIZE         = 64;
        constexpr u32 BLOCK_SIZE         = 256;  ///< Also in draw_lists_cs.hlsl.
        constexpr u32 MAX_OCCLUDER_DRAWS = 4096; ///< Per pipeline.

        constexpr u32 OCCLUDER_LISTS = static_cast<u32>(EnginePipelines::SIDE_COUNT);

        /** @brief Numbers that the shaders count. The order is also in culling.hlsl. */
        enum class VisibilityCounter : u8 {
            Visible,
            Hidden,
            Items,
            Skipped,
            Commands,
            Triangles,
            Entries, ///< Of the camera and all shadows.
            Count,
        };

        constexpr usize COUNTER_COUNT = static_cast<usize>(VisibilityCounter::Count);
#if WG_ENABLE_NON_RETAIL
        constexpr u32 COUNTER_SIZE = COUNTER_COUNT * sizeof(u32);
#endif

        [[nodiscard]] constexpr u32 get_group_count(u32 count, u32 size) noexcept {
            return (count + size - 1) / size;
        }

        [[nodiscard]] CullView to_cull_view(const ViewState& view) noexcept {
            CullView result{
                .view_from_world = view.gpu.view_from_world,
                .position        = view.position,
                .size_scale      = view.size_scale,
                .projection      = {view.size_scale * view.gpu.resolution.y / view.gpu.resolution.x, view.size_scale},
                .near_distance   = view.gpu.near_distance,
                .resolution      = view.gpu.resolution,
            };
            static_assert(sizeof(result.planes) == sizeof(view.frustum));
            std::memcpy(result.planes, &view.frustum, sizeof(view.frustum));
            return result;
        }

        [[nodiscard]] CullView to_cull_view(const ShadowView& view) noexcept {
            constexpr u32 ONLY_STATIC = 1 << 0; ///< The flags are also in culling.hlsl.
            constexpr u32 ONLY_MOVING = 1 << 1;
            CullView      result{};
            std::memcpy(result.planes, &view.frustum, sizeof(view.frustum));
            result.flags = view.objects == ShadowObjects::Static   ? ONLY_STATIC
                           : view.objects == ShadowObjects::Moving ? ONLY_MOVING
                                                                   : 0;
            return result;
        }

        /** @brief Return the largest number of views in one frame. */
        [[nodiscard]] u32 get_max_views(const RendererSettings& settings) noexcept {
            constexpr u32 CAMERA_AND_CASCADES = 5;
            return CAMERA_AND_CASCADES + 2 * std::max(settings.max_shadow_tiles_per_frame, ShadowCache::MAX_SIDES);
        }

        void add_clear_pass(rdg::RenderGraph& graph, std::initializer_list<rdg::BufferRef> buffers) noexcept {
            WG_ASSERT(buffers.size() == 4);
            graph.add_pass(
                "clear counters",
                [&](rdg::PassBuilder& pass) {
                    for (const rdg::BufferRef buffer : buffers) {
                        pass.copy_destination(buffer);
                    }
                },
                [targets = std::array{buffers.begin()[0], buffers.begin()[1], buffers.begin()[2], buffers.begin()[3]}](
                    rdg::PassContext& context
                ) {
                    for (const rdg::BufferRef buffer : targets) {
                        context.get_command_buffer().fill_buffer(context.get_buffer(buffer), 0, rhi::WHOLE_SIZE, 0);
                    }
                }
            );
        }

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_visibility_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.heading("Culling");
        panel.tweakable(IS_OCCLUSION_ENABLED);
        panel.tweakable(OCCLUDER_MIN_SIZE);
    }
#endif

    VisibilityPass::VisibilityPass(RenderSystemState& system) noexcept
        : m_system(system),
          m_lists(system.allocator) {}

    VisibilityPass::~VisibilityPass() {
        m_visibility.destroy(m_system.device);
#if WG_ENABLE_NON_RETAIL
        if (m_readback) {
            m_system.device.destroy(m_readback);
        }
#endif
    }

    Status VisibilityPass::initialize() noexcept {
        PipelineCache& pipelines = m_system.pipeline_cache;
        WG_TRY(m_lists.initialize(m_system.settings));
        WG_TRY(m_pyramid.initialize(pipelines));
        WG_TRY(pipelines.get(occluder_shader::SELECT_PASS, m_select_occluders));
        WG_TRY(pipelines.get(cull_shader::CULL_PASS, m_cull));
        WG_TRY(pipelines.get(transparent_shader::CULL_PASS, m_cull_transparent));
        WG_TRY(pipelines.get(list_shader::SUM_BLOCKS_PASS, m_sum_blocks));
        WG_TRY(pipelines.get(list_shader::SUM_ALL_PASS, m_sum_all));
        WG_TRY(pipelines.get(list_shader::PLACE_PASS, m_place));
        WG_TRY(pipelines.get(list_shader::WRITE_COMMANDS_PASS, m_write_commands));
        WG_TRY(pipelines.get(list_shader::WRITE_ITEMS_PASS, m_write_items));

        const u64 word_count = (u64{m_system.settings.max_instances} + 31) / 32;
        WG_TRY(m_visibility.create(m_system.device, "visibility", word_count * sizeof(u32)));
#if WG_ENABLE_NON_RETAIL
        const auto readback = m_system.device.create_buffer({
            .name   = "visibility counters",
            .size   = u64{COUNTER_SIZE} * READBACK_FRAMES,
            .usage  = rhi::BufferUsage::CopyDestination,
            .memory = rhi::MemoryKind::Readback,
        });
        WG_TRY(readback.status());
        m_readback = readback.value();
#endif
        return StatusCode::Ok;
    }

    Status VisibilityPass::add(
        const FrameBuild&      main_frame,
        bool                   is_cut,
        Span<const ShadowView> shadows,
        VisibilityResult&      out_result
    ) noexcept {
        WG_PROFILE_SCOPE("VisibilityPass::add");
        m_visibility.import(main_frame.graph, "visibility");
        m_occluder_pyramid       = {};
        m_finished_pyramid       = {};
        const ViewState* view    = &main_frame.view;
        bool             is_main = true;
#if WG_ENABLE_NON_RETAIL
        const DebugViewDesc& debug = m_system.debug.view;
        if (debug.is_culling_frozen) {
            if (!m_is_frozen) {
                m_frozen_view = main_frame.view;
            }

            const auto buffer = copy_to_frame(m_system.device, m_frozen_view.gpu);
            WG_TRY(buffer.status());
            m_frozen_view.buffer  = buffer.value();
            m_frozen_view.no_info = main_frame.view.no_info;
            view                  = &m_frozen_view;
            is_main               = false;
        }

        m_is_frozen             = debug.is_culling_frozen;
        const bool culls_on_cpu = debug.culls_on_cpu;
#else
        constexpr bool culls_on_cpu = false;
#endif

        const FrameBuild frame = main_frame.with_view(*view);
        WG_TRY(m_lists.update(frame, culls_on_cpu ? DrawLists::Selection::All : DrawLists::Selection::Transparent));
        const auto view_count = static_cast<u32>(shadows.size()) + 1;
        WG_ASSERT(view_count <= get_max_views(m_system.settings));
        const auto memory = m_system.device.allocate_frame_data(view_count * sizeof(CullView));
        WG_TRY(memory.status());
        m_cull_views = {
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = memory.value().data.size(),
        };
        for (u32 i = 0; i < view_count; ++i) {
            const CullView cull_view = i == 0 ? to_cull_view(*view) : to_cull_view(shadows[i - 1]);
            std::memcpy(memory.value().data.data() + i * sizeof(CullView), &cull_view, sizeof(CullView));
        }

        const rdg::TextureRef depth = add_occluders(frame, is_cut || !m_is_valid);
        m_occluder_pyramid          = m_pyramid.add(frame, "occluder pyramid", depth);
        m_is_valid                  = true;

        out_result =
            {.opaque = {}, .transparent = m_lists.get_transparent(), .depth = is_main ? depth : rdg::TextureRef()};

        DrawGroups&                 groups  = frame.scene.get_groups();
        const Span<const DrawBatch> batches = groups.get_batches();
        if (batches.empty()) {
            return StatusCode::Ok;
        }

        // The sizes follow the settings, so the graph reuses the buffers in every frame.
        const RendererSettings& settings = m_system.settings;
        const auto              create   = [&](rdg::GraphName name, u64 count, u64 stride) {
            return frame.graph.create_buffer(name, {.size = count * stride});
        };
        const u64   max_views   = get_max_views(settings);
        const u64   max_entries = max_views * settings.max_draw_groups;
        const Lists lists{
            .view_count         = view_count,
            .group_count        = static_cast<u32>(groups.get_opaque_groups().size()),
            .batch_count        = static_cast<u32>(batches.size()),
            .group_counts       = create("group counts", max_entries, sizeof(u32)),
            .visible            = create("visible instances", settings.max_visible_draws, sizeof(VisibleInstance)),
            .counters           = create("visibility counters", COUNTER_COUNT, sizeof(u32)),
            .block_starts       = create("block starts", max_entries / BLOCK_SIZE + 1, sizeof(Vec2u)),
            .starts             = create("group starts", max_entries + 1, sizeof(Vec2u)),
            .dispatch_arguments = create("dispatch arguments", 1, sizeof(rhi::DispatchArguments)),
            .items              = create("draw items", settings.max_visible_draws, sizeof(DrawItem)),
            .commands           = create("draw commands", max_entries, sizeof(DrawIndexedCommand)),
            .command_counts     = create(
                "draw command counts",
                max_views * settings.max_materials * DrawGroups::BATCHES_PER_MATERIAL,
                sizeof(u32)
            ),
        };
        add_culling(frame, m_occluder_pyramid, lists);
        add_list_passes(frame, lists);
        out_result.group_count = lists.group_count;
        out_result.lists       = {
            .batches        = batches,
            .item_buffer    = lists.items,
            .arguments      = lists.commands,
            .command_counts = lists.command_counts,
        };
        out_result.opaque = out_result.lists;
#if WG_ENABLE_NON_RETAIL
        add_readback(frame, lists);
        if (culls_on_cpu) {
            use_cpu_lists(out_result);
        }
#endif
        return StatusCode::Ok;
    }

#if WG_ENABLE_NON_RETAIL
    void VisibilityPass::use_cpu_lists(VisibilityResult& result) noexcept {
        result.opaque             = m_lists.get_opaque();
        result.depth              = {};
        m_occluder_pyramid        = {};
        m_system.debug.visibility = {
            .visible_instances = m_lists.get_visible_count(),
            .draw_commands     = static_cast<u32>(m_lists.get_opaque().commands.size()),
            .triangles         = m_lists.count_triangles(),
        };
    }
#endif

    rdg::TextureRef VisibilityPass::add_occluders(const FrameBuild& frame, bool is_cut) const noexcept {
        const Geometry&            geometry       = m_system.geometry;
        const DrawGroups::Buffers& groups         = frame.scene.get_groups().get_buffers();
        const rdg::TextureRef      depth          = frame.create_image("depth", DEPTH_FORMAT);
        const auto                 instance_count = static_cast<u32>(frame.scene.get_spheres().size());
        const rdg::BufferRef       items          = frame.graph.create_buffer(
            "occluder items",
            {.size = OCCLUDER_LISTS * MAX_OCCLUDER_DRAWS * sizeof(DrawItem)}
        );
        const rdg::BufferRef commands = frame.graph.create_buffer(
            "occluder commands",
            {.size = OCCLUDER_LISTS * MAX_OCCLUDER_DRAWS * sizeof(DrawIndexedCommand)}
        );
        const rdg::BufferRef counts =
            frame.graph.create_buffer("occluder counts", {.size = OCCLUDER_LISTS * sizeof(u32)});
        frame.graph.add_pass(
            "clear counters",
            [&](rdg::PassBuilder& pass) { pass.copy_destination(counts); },
            [=](rdg::PassContext& context) {
                context.get_command_buffer().fill_buffer(context.get_buffer(counts), 0, rhi::WHOLE_SIZE, 0);
            }
        );

        const occluder_shader::Params params{
            .instance_count = IS_OCCLUSION_ENABLED ? instance_count : 0,
            .max_draws      = MAX_OCCLUDER_DRAWS,
            .min_size       = OCCLUDER_MIN_SIZE,
            .uses_history   = is_cut ? 0u : 1u,
        };
        frame.graph.add_pass(
            "select occluders",
            [&](rdg::PassBuilder& pass) {
                for (const PersistentBuffer* const buffer :
                     {&geometry.get_mesh_buffer(), &groups.sets, &groups.groups, &m_visibility}) {
                    pass.read(buffer->ref, rhi::ShaderStage::Compute);
                }

                for (const rdg::BufferRef buffer : {items, commands, counts}) {
                    pass.write(buffer, rhi::ShaderStage::Compute);
                }

                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [&geometry, &groups, this, params, items, commands, counts, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const occluder_shader::Set2 resources{
                    .cull_views  = m_cull_views,
                    .meshes      = {.buffer = geometry.get_mesh_buffer().handle},
                    .draw_sets   = {.buffer = groups.sets.handle},
                    .draw_groups = {.buffer = groups.groups.handle},
                    .visibility  = {.buffer = m_visibility.handle},
                    .items       = {.buffer = context.get_buffer(items)},
                    .commands    = {.buffer = context.get_buffer(commands)},
                    .counts      = {.buffer = context.get_buffer(counts)},
                };
                if (m_select_occluders) {
                    rhi::CommandBuffer& command_buffer = context.get_command_buffer();
                    command_buffer.bind_pipeline(m_select_occluders);
                    command_buffer.bind_resources(1, common.get_bindings());
                    command_buffer.bind_resources(2, resources.get_bindings());
                    command_buffer.set_root_constants(params);
                    command_buffer.dispatch(get_group_count(params.instance_count, GROUP_SIZE));
                }
            }
        );
        frame.graph.add_pass(
            "occluders",
            [&](rdg::PassBuilder& pass) {
                pass.depth_target(depth, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Clear);
                pass.read(items, rhi::ShaderStage::Vertex);
                pass.read_indirect(commands);
                pass.read_indirect(counts);
                pass.read_index(geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [&system = m_system, items, commands, counts, common = frame.get_common_set()](rdg::PassContext& context) {
                const shaders::depth_vs_ps::Set2 resources{.draws = {.buffer = context.get_buffer(items)}};
                const auto&                      pipelines      = system.pipelines.depth_opaque;
                rhi::CommandBuffer&              command_buffer = context.get_command_buffer();
                if (!pipelines[0]) {
                    return;
                }

                command_buffer.bind_index_buffer(
                    system.geometry.get_buffer(GeometryStream::Indices).handle,
                    0,
                    rhi::IndexFormat::Uint32
                );
                for (u32 i = 0; i < OCCLUDER_LISTS; ++i) {
                    command_buffer.bind_pipeline(pipelines[i]);
                    if (i == 0) {
                        command_buffer.bind_resources(1, common.get_bindings());
                        command_buffer.bind_resources(2, resources.get_bindings());
                    }

                    command_buffer.draw_indexed_indirect({
                        .arguments    = context.get_buffer(commands),
                        .offset       = u64{i} * MAX_OCCLUDER_DRAWS * sizeof(DrawIndexedCommand),
                        .draw_count   = MAX_OCCLUDER_DRAWS,
                        .count        = context.get_buffer(counts),
                        .count_offset = i * sizeof(u32),
                    });
                }
            }
        );
        return depth;
    }

    void
    VisibilityPass::add_culling(const FrameBuild& frame, rdg::TextureRef pyramid, const Lists& lists) const noexcept {
        add_clear_pass(frame.graph, {lists.group_counts, lists.counters, lists.command_counts, m_visibility.ref});

        const Geometry&            geometry = m_system.geometry;
        const DrawGroups::Buffers& groups   = frame.scene.get_groups().get_buffers();
        const cull_shader::Params  params{
            .instance_count = static_cast<u32>(frame.scene.get_spheres().size()),
            .view           = 0,
            .group_count    = lists.group_count,
            .max_items      = m_system.settings.max_visible_draws,
        };
        frame.graph.add_pass(
            "cull",
            [&](rdg::PassBuilder& pass) {
                for (const PersistentBuffer* const buffer :
                     {&geometry.get_mesh_buffer(), &groups.sets, &groups.groups}) {
                    pass.read(buffer->ref, rhi::ShaderStage::Compute);
                }

                pass.read(pyramid, rhi::ShaderStage::Compute);
                for (const rdg::BufferRef buffer :
                     {lists.group_counts, lists.visible, lists.counters, m_visibility.ref}) {
                    pass.write(buffer, rhi::ShaderStage::Compute);
                }

                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [&geometry, &groups, this, params, pyramid, lists, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const cull_shader::Set2 resources{
                    .cull_views   = m_cull_views,
                    .meshes       = {.buffer = geometry.get_mesh_buffer().handle},
                    .draw_sets    = {.buffer = groups.sets.handle},
                    .draw_groups  = {.buffer = groups.groups.handle},
                    .pyramid      = context.get_view(pyramid),
                    .group_counts = {.buffer = context.get_buffer(lists.group_counts)},
                    .visible      = {.buffer = context.get_buffer(lists.visible)},
                    .visibility   = {.buffer = m_visibility.handle},
                    .counters     = {.buffer = context.get_buffer(lists.counters)},
                };
                if (m_cull) {
                    rhi::CommandBuffer& command_buffer = context.get_command_buffer();
                    command_buffer.bind_pipeline(m_cull);
                    command_buffer.bind_resources(1, common.get_bindings());
                    command_buffer.bind_resources(2, resources.get_bindings());
                    for (u32 i = 0; i < lists.view_count; ++i) {
                        cull_shader::Params view_params = params;
                        view_params.view                = i;
                        command_buffer.set_root_constants(view_params);
                        command_buffer.dispatch(get_group_count(params.instance_count, GROUP_SIZE));
                    }
                }
            }
        );
    }

    void VisibilityPass::add_list_passes(const FrameBuild& frame, const Lists& lists) const noexcept {
        const Geometry&            geometry = m_system.geometry;
        const DrawGroups::Buffers& groups   = frame.scene.get_groups().get_buffers();
        const list_shader::Params  params{
            .entry_count = lists.view_count * lists.group_count,
            .group_count = lists.group_count,
            .batch_count = lists.batch_count,
        };

        // A group count of zero takes it from the GPU.
        const auto add_step = [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, u32 group_count) {
            const bool is_indirect = group_count == 0;
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    for (const PersistentBuffer* const buffer :
                         {&geometry.get_mesh_buffer(), &groups.sets, &groups.groups, &groups.order}) {
                        pass.read(buffer->ref, rhi::ShaderStage::Compute);
                    }

                    pass.read(lists.visible, rhi::ShaderStage::Compute);
                    for (const rdg::BufferRef buffer :
                         {lists.group_counts,
                          lists.block_starts,
                          lists.starts,
                          lists.counters,
                          lists.items,
                          lists.commands,
                          lists.command_counts}) {
                        pass.write(buffer, rhi::ShaderStage::Compute);
                    }

                    if (is_indirect) {
                        pass.read_indirect(lists.dispatch_arguments);
                    } else {
                        pass.write(lists.dispatch_arguments, rhi::ShaderStage::Compute);
                    }

                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                },
                [&geometry, &groups, params, lists, pipeline, group_count, common = frame.get_common_set()](
                    rdg::PassContext& context
                ) {
                    const rhi::BufferHandle arguments = context.get_buffer(lists.dispatch_arguments);
                    const list_shader::Set2 resources{
                        .meshes             = {.buffer = geometry.get_mesh_buffer().handle},
                        .draw_sets          = {.buffer = groups.sets.handle},
                        .draw_groups        = {.buffer = groups.groups.handle},
                        .draw_order         = {.buffer = groups.order.handle},
                        .visible            = {.buffer = context.get_buffer(lists.visible)},
                        .group_counts       = {.buffer = context.get_buffer(lists.group_counts)},
                        .block_starts       = {.buffer = context.get_buffer(lists.block_starts)},
                        .starts             = {.buffer = context.get_buffer(lists.starts)},
                        .dispatch_arguments = {.buffer = arguments},
                        .counters           = {.buffer = context.get_buffer(lists.counters)},
                        .items              = {.buffer = context.get_buffer(lists.items)},
                        .commands           = {.buffer = context.get_buffer(lists.commands)},
                        .command_counts     = {.buffer = context.get_buffer(lists.command_counts)},
                    };
                    if (pipeline) {
                        rhi::CommandBuffer& command_buffer = context.get_command_buffer();
                        command_buffer.bind_pipeline(pipeline);
                        command_buffer.bind_resources(1, common.get_bindings());
                        command_buffer.bind_resources(2, resources.get_bindings());
                        command_buffer.set_root_constants(params);
                        if (group_count == 0) {
                            command_buffer.dispatch_indirect(arguments, 0);
                        } else {
                            command_buffer.dispatch(group_count);
                        }
                    }
                }
            );
        };
        const u32 block_count = get_group_count(params.entry_count, BLOCK_SIZE);
        add_step("sum blocks", m_sum_blocks, block_count);
        add_step("sum all", m_sum_all, 1);
        add_step("place groups", m_place, block_count);
        add_step("write commands", m_write_commands, get_group_count(params.entry_count, GROUP_SIZE));
        add_step("write items", m_write_items, 0);
    }

    rdg::TextureRef VisibilityPass::get_pyramid(const FrameBuild& frame, rdg::TextureRef depth) noexcept {
        if (!m_finished_pyramid) {
            m_finished_pyramid = m_pyramid.add(frame, "depth pyramid", depth);
        }

        return m_finished_pyramid;
    }

    ViewDraws
    VisibilityPass::hide_transparent(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef depth) noexcept {
        if (draws.commands.empty() || !m_occluder_pyramid) {
            return draws;
        }

        // A frozen view has no finished depth, so its occluders must be enough.
        rdg::TextureRef pyramid = m_occluder_pyramid;
#if WG_ENABLE_NON_RETAIL
        pyramid = m_is_frozen ? pyramid : get_pyramid(frame, depth);
#else
        pyramid = get_pyramid(frame, depth);
#endif

        const auto count  = static_cast<u32>(draws.commands.size());
        const auto memory = frame.system.device.allocate_frame_data(u64{count} * sizeof(DrawIndexedCommand));
        if (!memory) {
            return draws;
        }

        for (u32 i = 0; i < count; ++i) {
            const DrawCommand&       draw = draws.commands[i];
            const DrawIndexedCommand command{
                .index_count    = draw.index_count,
                .instance_count = 1,
                .first_index    = draw.first_index,
                .vertex_offset  = 0,
                .first_instance = draw.first_item,
            };
            std::memcpy(memory.value().data.data() + i * sizeof(command), &command, sizeof(command));
        }

        const shader::BufferRange source{
            .buffer = memory.value().buffer,
            .offset = memory.value().offset,
            .size   = memory.value().data.size(),
        };
        const rdg::BufferRef commands = frame.graph.create_buffer(
            "transparent commands",
            {.size = u64{m_system.settings.max_transparent_draws} * sizeof(DrawIndexedCommand)}
        );
        const Geometry& geometry = m_system.geometry;
        frame.graph.add_pass(
            "cull transparent",
            [&](rdg::PassBuilder& pass) {
                pass.read(geometry.get_mesh_buffer().ref, rhi::ShaderStage::Compute);
                pass.read(pyramid, rhi::ShaderStage::Compute);
                pass.write(commands, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [&geometry, this, count, source, items = draws.items, pyramid, commands, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const transparent_shader::Set2 resources{
                    .cull_views = m_cull_views,
                    .meshes     = {.buffer = geometry.get_mesh_buffer().handle},
                    .items      = items,
                    .source     = source,
                    .pyramid    = context.get_view(pyramid),
                    .commands   = {.buffer = context.get_buffer(commands)},
                };
                if (m_cull_transparent) {
                    rhi::CommandBuffer& command_buffer = context.get_command_buffer();
                    command_buffer.bind_pipeline(m_cull_transparent);
                    command_buffer.bind_resources(1, common.get_bindings());
                    command_buffer.bind_resources(2, resources.get_bindings());
                    command_buffer.set_root_constants(transparent_shader::Params{.count = count});
                    command_buffer.dispatch(get_group_count(count, GROUP_SIZE));
                }
            }
        );

        ViewDraws result = draws;
        result.arguments = commands;
        return result;
    }

#if WG_ENABLE_NON_RETAIL
    void VisibilityPass::add_readback(const FrameBuild& frame, const Lists& lists) noexcept {
        // The oldest entry belongs to a frame that the GPU has finished.
        if (m_readback_count >= READBACK_FRAMES) {
            u32 counters[COUNTER_COUNT];
            std::memcpy(
                counters,
                m_system.device.get_mapped_data(m_readback).data() + m_readback_count % READBACK_FRAMES * COUNTER_SIZE,
                sizeof(counters)
            );
            const auto get = [&](VisibilityCounter counter) { return counters[static_cast<usize>(counter)]; };
            m_system.debug.visibility = {
                .visible_instances = get(VisibilityCounter::Visible),
                .hidden_instances  = get(VisibilityCounter::Hidden),
                .draw_commands     = get(VisibilityCounter::Commands),
                .triangles         = get(VisibilityCounter::Triangles),
            };
            m_lists.report_full(get(VisibilityCounter::Skipped) > 0);
        }

        const rdg::BufferRef readback = frame.graph.import_buffer(
            "visibility readback",
            m_readback,
            {
                .before = m_readback_count == 0 ? rhi::ResourceState::Undefined : rhi::ResourceState::CopyDestination,
                .after  = rhi::ResourceState::CopyDestination,
            }
        );
        frame.graph.add_pass(
            "read counters",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(lists.counters);
                pass.copy_destination(readback);
                pass.keep();
            },
            [=,
             counters = lists.counters,
             offset   = u64{m_readback_count % READBACK_FRAMES} * COUNTER_SIZE](rdg::PassContext& context) {
                context.get_command_buffer().copy_buffer({
                    .source             = context.get_buffer(counters),
                    .destination        = context.get_buffer(readback),
                    .destination_offset = offset,
                    .size               = COUNTER_SIZE,
                });
            }
        );
        ++m_readback_count;
    }
#endif

} // namespace wmoge::render::detail
