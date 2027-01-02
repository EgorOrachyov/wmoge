// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "renderer_preview_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

namespace wmoge::render {

    using namespace detail;

    Result<Renderer*> create_renderer_preview(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) {
        return make_renderer<RendererPreview>(system, allocator, desc);
    }

    RendererPreview::RendererPreview(Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_draws(allocator),
          m_tonemap(system.device)
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_draw(system)
#endif
    {
    }

    RendererPreview::~RendererPreview() = default;

    Status RendererPreview::initialize(const RenderTarget& target) noexcept {
        WG_TRY(m_draws.initialize(m_system.settings));
        WG_TRY(m_exposure.initialize(m_system.pipeline_cache));
        WG_TRY(m_tonemap.initialize(m_system.pipeline_cache));
        return set_target(target);
    }

    Status RendererPreview::set_target(const RenderTarget& target) noexcept {
        WG_VERIFY(target.width > 0 && target.height > 0, "Skip rendering while the target has no size");
        if (target.format != m_target.format) {
            WG_TRY(m_copy.set_format(m_system.pipeline_cache, target.format));
#if WG_ENABLE_NON_RETAIL
            WG_TRY(m_debug_draw.set_format(target.format));
#endif
        }

        m_target = target;
        return StatusCode::Ok;
    }

    Status RendererPreview::render(const RenderContext& context) noexcept {
        WG_PROFILE_SCOPE("RendererPreview::render");
        ViewState           view;
        ViewHistory         history(m_system.device);
        const rhi::Extent3D extent{.width = m_target.width, .height = m_target.height};
        WG_TRY(make_view(m_system, context, context.post_process.exposure, {.extent = extent}, history, view));

        const FrameBuild frame{
            .graph         = context.graph,
            .system        = m_system,
            .scene         = context.scene.get_state(),
            .view          = view,
            .extent        = extent,
            .output_extent = extent,
        };
        WG_TRY(m_draws.update(frame, DrawLists::Selection::All));

        const rdg::TextureRef depth   = frame.create_image("depth", DEPTH_FORMAT);
        const rdg::TextureRef light   = frame.create_image("light", LIGHT_FORMAT);
        const Vec3            ambient = view.gpu.ambient_above * view.gpu.exposure;
        add_draw_pass(frame, "depth", m_draws.get_opaque(), DrawPass::Depth, [&](rdg::PassBuilder& pass) {
            pass.depth_target(depth, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Clear);
        });
        add_draw_pass(frame, "forward", m_draws.get_opaque(), DrawPass::Forward, [&](rdg::PassBuilder& pass) {
            pass.render_target(0, light, rhi::LoadOp::Clear, {ambient.x, ambient.y, ambient.z, 1.0f});
            pass.depth_target(depth, rdg::DepthAccess::ReadOnly, rhi::LoadOp::Load);
        });
        static_cast<void>(add_transparent_pass(frame, m_draws.get_transparent(), depth, light));

        // Only the color grading of all built-in image effects.
        PostProcessSettings post_process;
        post_process.exposure     = {.ev = context.post_process.exposure.ev};
        post_process.tone_mapping = context.post_process.tone_mapping;
        post_process.bloom        = {.strength = 0.0f};
        ExposureResult exposure;
        WG_TRY(m_exposure.add(frame, light, extent, post_process.exposure, history, 0.0f, true, exposure));
        const rdg::TextureRef          black = m_system.textures.get_black();
        rdg::TextureRef                image = light;
        const ScreenEffectPass::Inputs inputs{.extent = extent, .depth = depth, .normal = {}};
        m_screen_effects.select(m_system, context.screen_effects);
        WG_TRY(m_screen_effects.add(frame, ScreenEffectPoint::BeforeToneMapping, inputs, image));
        image = m_tonemap.add(frame, image, black, black, exposure, post_process, context.color_table_blend);
        WG_TRY(m_screen_effects.add(frame, ScreenEffectPoint::AfterToneMapping, inputs, image));
        m_copy.add(frame, image, context.target);
#if WG_ENABLE_NON_RETAIL
        m_debug_draw.add(
            frame,
            context.camera,
            get_debug_shapes(context.scene.get_read_packet()),
            depth,
            {.texture      = context.target,
             .width        = m_target.width,
             .height       = m_target.height,
             .depth_extent = frame.extent}
        );
#endif
        return StatusCode::Ok;
    }

} // namespace wmoge::render
