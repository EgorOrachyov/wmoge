// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "../passes/draw_lists_internal.hpp"
#include "../passes/gbuffer_pass_internal.hpp"

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

namespace wmoge::render::detail {

    /** @brief Replaces the final image by the selected debug view. */
    class DebugViewPass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return the color to show, which is the given one without a debug view. */
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild& frame,
            const GBuffer&    gbuffer,
            const ViewDraws&  draws,
            rdg::TextureRef   color) const noexcept;

    private:
        void add_surface_view(const FrameBuild& frame, const GBuffer& gbuffer, rdg::TextureRef output) const noexcept;
        void add_texture_view(const FrameBuild& frame, rdg::TextureRef output) const noexcept;
        void add_geometry_view(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef output) const noexcept;

    private:
        rhi::ComputePipelineHandle  m_surface;
        rhi::ComputePipelineHandle  m_texture;
        rhi::GraphicsPipelineHandle m_overdraw;
        rhi::GraphicsPipelineHandle m_wireframe;
    };

} // namespace wmoge::render::detail

#endif
