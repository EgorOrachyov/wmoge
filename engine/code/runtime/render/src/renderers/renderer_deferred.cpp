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

    RendererDeferred::RendererDeferred([[maybe_unused]] Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_visibility(system)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_draw(system)
#endif
    {
    }

    RendererDeferred::~RendererDeferred() = default;

    Status RendererDeferred::initialize(const RenderTarget& target) noexcept {
        WG_TRY(m_visibility.initialize());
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

        const bool is_cut = !m_history.is_valid;
        ViewState  view;
        WG_TRY(make_view(m_system, context, *post_process, m_target, m_history, view));
        const FrameBuild frame{
            .graph  = context.graph,
            .system = m_system,
            .scene  = context.scene.get_state(),
            .view   = view,
            .extent = {.width = m_target.width, .height = m_target.height},
        };

        // Visibility
        VisibilityResult visible;
        WG_TRY(m_visibility.add(frame, is_cut, visible));

        // Surfaces
        const GBuffer gbuffer = m_gbuffer.add(frame, visible.opaque, visible.depth);

        // Light
        const rdg::TextureRef light = m_lighting.add(frame, gbuffer);

        // Air
        const ViewDraws transparent = m_visibility.hide_transparent(frame, visible.transparent, gbuffer.depth);
        add_transparent_pass(frame, transparent, gbuffer.depth, light);

        // Image
        rdg::TextureRef color = m_tonemap.add(frame, light);
#if WG_ENABLE_NON_RETAIL
        update_debug_state(gbuffer, light, color);
        color = m_debug_view.add(frame, gbuffer, visible.opaque, color);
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
            {.name = "occluders", .texture = m_visibility.get_occluders(), .mip_count = DepthPyramidPass::MIP_COUNT},
        };
        debug.textures.clear();
        for (const DebugTexture& texture : textures) {
            if (texture.texture) {
                debug.textures.push_back(texture);
            }
        }
    }
#endif

} // namespace wmoge::render
