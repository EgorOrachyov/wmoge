// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "renderer_deferred_internal.hpp"

#include "../debug/scene_shapes_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

namespace wmoge::render {

    using namespace detail;

    Result<Renderer*> create_renderer_deferred(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) {
        return make_renderer<RendererDeferred>(system, allocator, desc);
    }

    RendererDeferred::RendererDeferred(Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_draws(allocator)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_draw(system)
#endif
    {
    }

    RendererDeferred::~RendererDeferred() = default;

    Status RendererDeferred::initialize(const RenderTarget& target) noexcept {
        WG_TRY(m_draws.initialize(m_system.settings));
        WG_TRY(m_lighting.initialize(m_system.pipeline_cache));
        WG_TRY(m_tonemap.initialize(m_system.pipeline_cache));
#if WG_ENABLE_NON_RETAIL
        WG_TRY(m_debug_view.initialize(m_system.pipeline_cache));
#endif
        return set_target(target);
    }

    Status RendererDeferred::set_target(const RenderTarget& target) noexcept {
        WG_VERIFY(target.width > 0 && target.height > 0, "Skip rendering while the target has no size");
        if (target.format != m_target.format) {
            WG_TRY(m_copy.set_format(m_system.pipeline_cache, target.format));
#if WG_ENABLE_NON_RETAIL
            WG_TRY(m_debug_draw.set_format(target.format));
#endif
        }

        if (target != m_target) {
            m_history.drop();
        }

        m_target = target;
        return StatusCode::Ok;
    }

    Status RendererDeferred::render(const RenderContext& context) noexcept {
        WG_PROFILE_SCOPE("RendererDeferred::render");
        if (context.camera_cut) {
            m_history.drop();
        }

        const PostProcessSettings* post_process = &context.post_process;
#if WG_ENABLE_NON_RETAIL
        post_process = m_system.debug.overrides_image ? &m_system.debug.image : post_process;
#endif

        ViewState view;
        WG_TRY(make_view(m_system, context, *post_process, m_target, m_history, view));
        const FrameBuild frame{
            .graph  = context.graph,
            .system = m_system,
            .scene  = context.scene.get_state(),
            .view   = view,
            .extent = {.width = m_target.width, .height = m_target.height},
        };

        // Visibility
        WG_TRY(m_draws.update(frame));

        // Surfaces
        const GBuffer gbuffer = m_gbuffer.add(frame, m_draws);

        // Light
        const rdg::TextureRef light = m_lighting.add(frame, gbuffer);

        // Air
        add_transparent_pass(frame, m_draws, gbuffer.depth, light);

        // Image
        rdg::TextureRef color = m_tonemap.add(frame, light);
#if WG_ENABLE_NON_RETAIL
        update_debug_state(gbuffer, light, color);
        color = m_debug_view.add(frame, gbuffer, m_draws, color);
#endif
        m_copy.add(frame.graph, color, context.target);

        // Overlay
#if WG_ENABLE_NON_RETAIL
        const DebugDrawPass::Target target{
            .texture      = context.target,
            .width        = m_target.width,
            .height       = m_target.height,
            .depth_extent = frame.extent,
        };
        const DebugShapes game_shapes = get_debug_shapes(context.scene.get_read_packet());
        m_debug_draw.add(frame, context.camera, game_shapes, gbuffer.depth, target);
        m_debug_draw.add(frame, context.camera, update_scene_shapes(frame), gbuffer.depth, target);
#endif
        return StatusCode::Ok;
    }

#if WG_ENABLE_NON_RETAIL
    void RendererDeferred::update_debug_state(
        const GBuffer&  gbuffer,
        rdg::TextureRef light,
        rdg::TextureRef color
    ) noexcept {
        DebugState&        debug      = m_system.debug;
        const DebugTexture textures[] = {
            {.name = "light", .texture = light},
            {.name = "color", .texture = color},
            {.name = "gbuffer light", .texture = gbuffer.light},
            {.name = "gbuffer motion", .texture = gbuffer.motion},
            {.name = "depth", .texture = gbuffer.depth},
        };
        debug.textures.clear();
        debug.textures.append(Span<const DebugTexture>(textures));
        debug.visible_instances = m_draws.get_visible_count();
        debug.draw_commands     = static_cast<u32>(m_draws.get_opaque().size() + m_draws.get_transparent().size());
        debug.triangles         = m_draws.count_triangles();
    }
#endif

} // namespace wmoge::render
