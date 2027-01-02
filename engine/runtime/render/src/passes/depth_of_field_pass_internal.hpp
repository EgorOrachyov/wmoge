// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Lens for shaders. */
    struct FocusValues {
        f32 strength    = 0.0f; ///< Blur of the sky as a part of the image height.
        f32 focus_depth = 1.0f; ///< Value of the depth texture in the focus.
    };

    [[nodiscard]] FocusValues get_focus_values(const ViewState& view, const DepthOfField& settings) noexcept;

    /** @brief Blurs everything that is not in focus. */
    class DepthOfFieldPass {
    public:
        struct Result {
            rdg::TextureRef image;
            rdg::TextureRef near_part; ///< Null without the effect.
            rdg::TextureRef far_part;
        };

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return the same image if the effect is off. */
        [[nodiscard]] Result
        add(const FrameBuild&    frame,
            rdg::TextureRef      image,
            const rhi::Extent3D& extent,
            rdg::TextureRef      depth,
            const DepthOfField&  settings) const noexcept;

    private:
        rhi::ComputePipelineHandle m_prepare;
        rhi::ComputePipelineHandle m_measure;
        rhi::ComputePipelineHandle m_spread;
        rhi::ComputePipelineHandle m_blur;
        rhi::ComputePipelineHandle m_fill;
        rhi::ComputePipelineHandle m_combine;
    };

} // namespace wmoge::render::detail
