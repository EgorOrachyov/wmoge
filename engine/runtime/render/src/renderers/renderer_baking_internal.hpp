// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../passes/draw_lists_internal.hpp"
#include "../passes/gbuffer_pass_internal.hpp"

#include <wmoge/render/render_system.hpp>
#include <wmoge/render/renderer.hpp>

namespace wmoge::render {

    [[nodiscard]] Result<Renderer*>
    create_renderer_baking(RenderSystem& system, Allocator& allocator, const RendererDesc& desc);

    /**
     * @brief Shows the base color of opaque surfaces in the left half of the target and their emission in nits in the
     * right half, without lights. Alpha is zero where nothing is visible. The target must allow shader writes and have
     * the format Rgba16Float. Development only.
     */
    class RendererBaking final : public Renderer {
    public:
        static constexpr MaterialPasses PASSES = MaterialPass::Depth | MaterialPass::GBuffer;

        RendererBaking(Allocator& allocator, detail::RenderSystemState& system) noexcept;
        ~RendererBaking() override;

        Status initialize(const RenderTarget& target) noexcept;

        Status render(const RenderContext& context) noexcept override;
        Status set_target(const RenderTarget& target) noexcept override;
        [[nodiscard]] MaterialPasses get_material_passes() const noexcept override { return PASSES; }

    private:
        detail::RenderSystemState& m_system;
        detail::DrawLists          m_draws;
        rhi::ComputePipelineHandle m_split;
        RenderTarget               m_target;
    };

} // namespace wmoge::render
