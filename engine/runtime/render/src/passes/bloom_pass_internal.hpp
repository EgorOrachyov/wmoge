// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Spreads light around bright places, like a lens does. */
    class BloomPass {
    public:
        static constexpr u32 MIP_COUNT = 6;

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return an image whose largest mip has half the size, or black without bloom. */
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild&    frame,
            rdg::TextureRef      light,
            const rhi::Extent3D& extent,
            const Bloom&         settings) const noexcept;

    private:
        rhi::ComputePipelineHandle m_reduce;
        rhi::ComputePipelineHandle m_enlarge;
    };

} // namespace wmoge::render::detail
