// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../debug/debug_draw_pass_internal.hpp"
#include "../debug/debug_view_pass_internal.hpp"
#include "../passes/ambient_occlusion_pass_internal.hpp"
#include "../passes/bloom_pass_internal.hpp"
#include "../passes/cloud_pass_internal.hpp"
#include "../passes/decal_pass_internal.hpp"
#include "../passes/depth_of_field_pass_internal.hpp"
#include "../passes/exposure_pass_internal.hpp"
#include "../passes/fake_light_pass_internal.hpp"
#include "../passes/flare_pass_internal.hpp"
#include "../passes/gbuffer_pass_internal.hpp"
#include "../passes/lighting_pass_internal.hpp"
#include "../passes/motion_blur_pass_internal.hpp"
#include "../passes/output_passes_internal.hpp"
#include "../passes/reflections_pass_internal.hpp"
#include "../passes/screen_effect_pass_internal.hpp"
#include "../passes/shadow_pass_internal.hpp"
#include "../passes/sky_cubemap_pass_internal.hpp"
#include "../passes/taa_pass_internal.hpp"
#include "../passes/upscaler_pass_internal.hpp"
#include "../passes/view_cells_pass_internal.hpp"
#include "../passes/visibility_pass_internal.hpp"

#include <wmoge/render/render_system.hpp>
#include <wmoge/render/renderer.hpp>

namespace wmoge::render {

    [[nodiscard]] Result<Renderer*>
    create_renderer_deferred(RenderSystem& system, Allocator& allocator, const RendererDesc& desc);

    /** @brief Renderer of the game and of scenes in the editor. Lights the surfaces of a G-buffer. */
    class RendererDeferred final : public Renderer {
    public:
        static constexpr MaterialPasses PASSES =
            MaterialPass::Depth | MaterialPass::GBuffer | MaterialPass::Transparent;

        RendererDeferred(Allocator& allocator, detail::RenderSystemState& system) noexcept;
        ~RendererDeferred() override;

        Status initialize(const RenderTarget& target) noexcept;

        Status render(const RenderContext& context) noexcept override;
        Status set_target(const RenderTarget& target) noexcept override;
        [[nodiscard]] MaterialPasses get_material_passes() const noexcept override { return PASSES; }

    private:
        detail::RenderSystemState&   m_system;
        RenderTarget                 m_target;
        detail::ViewHistory          m_history;
        detail::ViewCellsPass        m_view_cells;
        detail::ShadowPass           m_shadows;
        detail::VisibilityPass       m_visibility;
        detail::GBufferPass          m_gbuffer;
        detail::DecalPass            m_decals;
        detail::FakeLightPass        m_fake_lights;
        detail::AmbientOcclusionPass m_occlusion;
        detail::LightingPass         m_lighting;
        detail::ReflectionsPass      m_reflections;
        detail::SkyPass              m_sky;
        detail::CloudPass            m_clouds;
        detail::SkyCubemapPass       m_sky_cubemap;
        detail::FogPass              m_fog;
        detail::TaaPass              m_taa;
        detail::UpscalerPass         m_upscaler;
        detail::DepthOfFieldPass     m_depth_of_field;
        detail::MotionBlurPass       m_motion_blur;
        detail::ExposurePass         m_exposure;
        detail::BloomPass            m_bloom;
        detail::FlarePass            m_flares;
        detail::TonemapPass          m_tonemap;
        detail::ScreenEffectPass     m_screen_effects;
        detail::CopyPass             m_copy;
#if WG_ENABLE_NON_RETAIL
        detail::DebugViewPass m_debug_view;
        detail::DebugDrawPass m_debug_draw;
#endif
    };

} // namespace wmoge::render
