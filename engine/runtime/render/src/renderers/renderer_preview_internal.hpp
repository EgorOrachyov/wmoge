// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../debug/debug_draw_pass_internal.hpp"
#include "../passes/draw_lists_internal.hpp"
#include "../passes/output_passes_internal.hpp"
#include "../passes/screen_effect_pass_internal.hpp"

#include <wmoge/render/render_system.hpp>
#include <wmoge/render/renderer.hpp>

namespace wmoge::render {

    [[nodiscard]] Result<Renderer*>
    create_renderer_preview(RenderSystem& system, Allocator& allocator, const RendererDesc& desc);

    /**
     * @brief Small forward renderer for previews and tests: the sun and ambient light without shadows.
     * It selects objects on the CPU, so its images are a reference for renderers that use the GPU.
     */
    class RendererPreview final : public Renderer {
    public:
        static constexpr MaterialPasses PASSES =
            MaterialPass::Depth | MaterialPass::Forward | MaterialPass::Transparent;

        RendererPreview(Allocator& allocator, detail::RenderSystemState& system) noexcept;
        ~RendererPreview() override;

        Status initialize(const RenderTarget& target) noexcept;

        Status render(const RenderContext& context) noexcept override;
        Status set_target(const RenderTarget& target) noexcept override;
        [[nodiscard]] MaterialPasses get_material_passes() const noexcept override { return PASSES; }

    private:
        detail::RenderSystemState& m_system;
        detail::DrawLists          m_draws;
        RenderTarget               m_target;
        detail::ExposurePass       m_exposure;
        detail::ScreenEffectPass   m_screen_effects;
        detail::TonemapPass        m_tonemap;
        detail::CopyPass           m_copy;
#if WG_ENABLE_NON_RETAIL
        detail::DebugDrawPass m_debug_draw;
#endif
    };

} // namespace wmoge::render
