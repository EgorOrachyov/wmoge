// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"
#include "view_history_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Exposure of the finished image. Exactly one of the members is set. */
    struct ExposureResult {
        rdg::BufferRef      state; ///< `ExposureState` if only the GPU knows it.
        rhi::BufferHandle   state_buffer;
        shader::BufferRange constant; ///< `ExposureState` in frame memory.
        rdg::BufferRef      histogram;
    };

    /** @brief Return the factor that brings the brightest value of an EV100 to one. */
    [[nodiscard]] f32 get_exposure_factor(f32 ev) noexcept;

    /** @brief Chooses the exposure of the next image from the brightness of the current one. */
    class ExposurePass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;

        /**
         * @brief Measure an image if the exposure is automatic.
         * @param is_cut Take the new exposure at once.
         */
        Status
        add(const FrameBuild&    frame,
            rdg::TextureRef      light,
            const rhi::Extent3D& extent,
            const Exposure&      settings,
            const ViewHistory&   history,
            f32                  delta_time,
            bool                 is_cut,
            ExposureResult&      out_result) const noexcept;

    private:
        rhi::ComputePipelineHandle m_count;
        rhi::ComputePipelineHandle m_adapt;
    };

} // namespace wmoge::render::detail
