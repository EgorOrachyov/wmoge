// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Blurs the image along the motion while the shutter is open. */
    class MotionBlurPass {
    public:
        struct Inputs {
            rdg::TextureRef image;
            rhi::Extent3D   extent; ///< Of the image.
            rdg::TextureRef depth;
            rdg::TextureRef motion;
            f32             delta_time = 0.0f; ///< Seconds since the last image, in which the motion happened.
        };

        struct Result {
            rdg::TextureRef image;
            rdg::TextureRef tiles; ///< Null without the effect.
        };

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return the same image if the effect is off or time stands still. */
        [[nodiscard]] Result
        add(const FrameBuild& frame, const Inputs& inputs, const MotionBlur& settings) const noexcept;

    private:
        rhi::ComputePipelineHandle m_measure;
        rhi::ComputePipelineHandle m_spread;
        rhi::ComputePipelineHandle m_blur;
    };

} // namespace wmoge::render::detail
