// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Turns HDR light into the colors of a display, encoded as sRGB. */
    class TonemapPass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;
        [[nodiscard]] rdg::TextureRef add(const FrameBuild& frame, rdg::TextureRef light) const noexcept;

    private:
        rhi::ComputePipelineHandle m_pipeline;
    };

    /** @brief Draws the finished image into the target, which may not allow writes from compute shaders. */
    class CopyPass {
    public:
        /** @brief Create the pipeline for a format of the target. */
        Status set_format(PipelineCache& pipelines, rhi::Format format) noexcept;
        void add(rdg::RenderGraph& graph, rdg::TextureRef color, rdg::TextureRef target) const noexcept;

    private:
        rhi::GraphicsPipelineHandle m_pipeline;
        bool                        m_is_srgb = false;
    };

} // namespace wmoge::render::detail
