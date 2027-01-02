// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Lights the G-buffer. The result is HDR light with exposure, still without reflections. */
    class LightingPass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild& frame, const GBuffer& gbuffer, rdg::TextureRef occlusion) const noexcept;

    private:
        rhi::ComputePipelineHandle m_pipeline;
    };

} // namespace wmoge::render::detail
