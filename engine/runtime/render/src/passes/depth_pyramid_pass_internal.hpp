// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Farthest and nearest depth of areas of the image. Mip zero covers two pixels each way. */
    struct DepthPyramidPass {
        static constexpr u32 MIP_COUNT = 8;

        Status initialize(PipelineCache& pipelines) noexcept;

        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild& frame, rdg::GraphName name, rdg::TextureRef depth) const noexcept;

    private:
        rhi::ComputePipelineHandle m_pipeline;
    };

} // namespace wmoge::render::detail
