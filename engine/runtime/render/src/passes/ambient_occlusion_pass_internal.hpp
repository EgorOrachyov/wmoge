// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Measures how much light from the surroundings reaches each surface. */
    class AmbientOcclusionPass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;

        /**
         * @brief Return a texture with one where all light arrives.
         * @param uses_taa Change the noise in each frame, because TAA removes it.
         */
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild&       frame,
            const GBuffer&          gbuffer,
            const AmbientOcclusion& settings,
            bool                    uses_taa) const noexcept;

    private:
        rhi::ComputePipelineHandle m_trace;
        rhi::ComputePipelineHandle m_smooth;
        rhi::ComputePipelineHandle m_enlarge;
    };

} // namespace wmoge::render::detail
