// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "sky_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Shape of the clouds in this frame. Empty without any. */
    struct CloudNoise {
        shader::BufferRange info;
        rdg::TextureRef     shape;
        rdg::TextureRef     detail;
        Vec2                offset; ///< Meters that the wind has moved the clouds.
    };

    /** @brief Marches through the layer of clouds at low resolution and keeps the result for the next frames. */
    class CloudPass {
    public:
        explicit CloudPass(rhi::Device& device) noexcept
            : m_device(device) {}
        ~CloudPass();

        CloudPass(const CloudPass&)            = delete;
        CloudPass& operator=(const CloudPass&) = delete;

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return whether the environment has any clouds. */
        [[nodiscard]] static bool is_visible(const Environment& environment) noexcept;

        /**
         * @brief Calculate the shadow on the ground before anything uses the sun.
         * @param haze Covers distant clouds.
         * @return Shadow for `LightInputs`, or null without clouds.
         */
        [[nodiscard]] Result<const PersistentTexture*>
        add_shadow(const FrameBuild& frame, const HazeInputs& haze) noexcept;

        /** @brief Return the inputs of shaders that draw clouds on their own. Call it after `add_shadow`. */
        [[nodiscard]] CloudNoise get_noise() const noexcept;

        /** @brief Return the image of the clouds at half resolution, or null without any. */
        [[nodiscard]] Result<rdg::TextureRef>
        add(const FrameBuild& frame, const SkyTiles& tiles, ViewHistory& history) const noexcept;

    private:
        Status create_textures() noexcept;
        void add_noise(const FrameBuild& frame) const noexcept;

    private:
        rhi::Device&               m_device;
        rhi::ComputePipelineHandle m_shape_pipeline;
        rhi::ComputePipelineHandle m_detail_pipeline;
        rhi::ComputePipelineHandle m_shadow_pipeline;
        rhi::ComputePipelineHandle m_march;
        rhi::ComputePipelineHandle m_blend;
        PersistentTexture          m_shape; ///< Noise. Created with the first clouds.
        PersistentTexture          m_detail;
        PersistentTexture          m_shadow;
        shader::BufferRange        m_info;   ///< Of the current frame.
        Vec2                       m_offset; ///< Of the current frame.
        rdg::TextureRef            m_haze;   ///< Null without any.
    };

} // namespace wmoge::render::detail
