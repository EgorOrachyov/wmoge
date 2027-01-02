// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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

    /** @brief Offset of the camera in one image. */
    struct Jitter {
        Vec2 offset;    ///< Pixels.
        u32  count = 1; ///< Images until the offsets repeat.
    };

    /**
     * @brief Return the offset of an image.
     * @param scale Size of the rendered image divided by the size of the result.
     */
    [[nodiscard]] Jitter get_jitter(u32 frame, f32 scale = 1.0f) noexcept;

} // namespace wmoge::render::detail
