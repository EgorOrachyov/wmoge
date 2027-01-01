// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"
#include "view_history_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Smooths edges and noise with earlier images. */
    class TaaPass {
    public:
        struct Inputs {
            rdg::TextureRef light;
            rdg::TextureRef depth;
            rdg::TextureRef motion;
            rdg::TextureRef reactive; ///< Opacity of everything that writes no motion.
        };

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return the image for the next effects, which is also the history of the next frame. */
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild& frame, const Inputs& inputs, const ViewHistory& history) const noexcept;

    private:
        rhi::ComputePipelineHandle m_pipeline;
    };

    /** @brief Return the offset of the camera in pixels. It repeats after a few frames. */
    [[nodiscard]] Vec2 get_taa_jitter(u32 frame) noexcept;

} // namespace wmoge::render::detail
