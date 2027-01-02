// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../passes/depth_of_field_pass_internal.hpp"
#include "../passes/draw_lists_internal.hpp"
#include "../passes/exposure_pass_internal.hpp"
#include "../passes/gbuffer_pass_internal.hpp"

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

namespace wmoge::render::detail {

    /** @brief Replaces the final image by the selected debug view. */
    class DebugViewPass {
    public:
        struct Inputs {
            const GBuffer&        gbuffer;
            const ViewDraws&      draws;
            rdg::TextureRef       light;
            rdg::TextureRef       old_image; ///< Null without history.
            rdg::TextureRef       color;     ///< Finished image.
            const ExposureResult& exposure;
            const Exposure&       settings;
            FocusValues           focus;
            rdg::TextureRef       sky;    ///< Mask of the tiles that show sky, or null.
            rdg::TextureRef       clouds; ///< Null without any.
        };

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return the image to show, which is the finished one without a debug view. The size can differ. */
        [[nodiscard]] rdg::TextureRef add(const FrameBuild& frame, const Inputs& inputs) const noexcept;

    private:
        void add_surface_view(const FrameBuild& frame, const Inputs& inputs, rdg::TextureRef output) const noexcept;
        void add_texture_view(const FrameBuild& frame, rdg::TextureRef output) const noexcept;
        void add_geometry_view(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef output) const noexcept;
        void add_fog_view(const FrameBuild& frame, rdg::TextureRef depth, rdg::TextureRef output) const noexcept;
        void add_sky_view(const FrameBuild& frame, const Inputs& inputs, rdg::TextureRef output) const noexcept;
        void add_history_view(const FrameBuild& frame, const Inputs& inputs, rdg::TextureRef output) const noexcept;
        [[nodiscard]] rdg::TextureRef add_histogram_view(const FrameBuild& frame, const Inputs& inputs) const noexcept;

    private:
        rhi::ComputePipelineHandle  m_surface;
        rhi::ComputePipelineHandle  m_fog;
        rhi::ComputePipelineHandle  m_sky;
        rhi::ComputePipelineHandle  m_sky_cubemap;
        rhi::ComputePipelineHandle  m_texture;
        rhi::ComputePipelineHandle  m_history;
        rhi::ComputePipelineHandle  m_histogram;
        rhi::GraphicsPipelineHandle m_overdraw;
        rhi::GraphicsPipelineHandle m_wireframe;
    };

} // namespace wmoge::render::detail

#endif
