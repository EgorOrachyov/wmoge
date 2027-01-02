// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "sky_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Return the reach of the fog grid in meters, or zero if fog is off. */
    [[nodiscard]] f32 get_fog_distance() noexcept;

    /** @brief Visible fog volumes on the GPU. */
    struct FogVolumes {
        shader::BufferRange volumes;
        bool                has_fog = false; ///< At least one of them adds fog.
    };

    /** @brief Collects fog and its light in a grid in front of the camera. */
    class FogPass {
    public:
        Status initialize(PipelineCache& pipelines) noexcept;

        /**
         * @brief Fill the grid. The result is empty if the air is clear.
         * @param haze Joins the fog in all shaders that use it.
         * @param history Keeps the light of the last grid.
         */
        [[nodiscard]] Result<FogInputs>
        add(const FrameBuild& frame,
            const FogVolumes& volumes,
            const HazeInputs& haze,
            ViewHistory&      history) const noexcept;

        /** @brief Put the fog of the frame in front of opaque surfaces and return the new image. */
        [[nodiscard]] rdg::TextureRef
        apply(const FrameBuild& frame, rdg::TextureRef depth, rdg::TextureRef light) const noexcept;

    private:
        rhi::ComputePipelineHandle m_density;
        rhi::ComputePipelineHandle m_light;
        rhi::ComputePipelineHandle m_sum;
        rhi::ComputePipelineHandle m_apply;
    };

} // namespace wmoge::render::detail
