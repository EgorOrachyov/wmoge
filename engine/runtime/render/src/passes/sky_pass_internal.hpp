// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/scene_probes_internal.hpp"
#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Parts of the image that show sky. */
    struct SkyTiles {
        rdg::TextureRef mask;      ///< One pixel for each tile.
        rdg::BufferRef  tiles;     ///< Those with sky.
        rdg::BufferRef  arguments; ///< Three entries of `rhi::DispatchArguments`.

        static constexpr u64 SKY_ARGUMENTS   = 0; ///< Bytes. One group for each tile.
        static constexpr u64 VIEW_ARGUMENTS  = 12;
        static constexpr u64 CLOUD_ARGUMENTS = 24; ///< A quarter of the image in both directions.
    };

    /** @brief Everything that shaders need to read the sky of an atmosphere. */
    struct SkyTables {
        shader::BufferRange air;
        rdg::TextureRef     transmittance;
        rdg::TextureRef     scattering;
        rdg::TextureRef     view;
    };

    /** @brief Haze between the camera and distant objects. */
    struct HazeInputs {
        rdg::TextureRef volume;          ///< Null without any.
        Vec3            light;           ///< Lux above the air.
        f32             distance = 0.0f; ///< Meters along the view that the volume covers.
    };

    /** @brief Draws everything behind all objects. Calculates the color of the air if the sky is an atmosphere. */
    class SkyPass {
    public:
        explicit SkyPass(rhi::Device& device) noexcept
            : m_device(device) {}
        ~SkyPass();

        SkyPass(const SkyPass&)            = delete;
        SkyPass& operator=(const SkyPass&) = delete;

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return whether the environment has a sky. */
        [[nodiscard]] static bool is_visible(const Environment& environment) noexcept;

        /** @brief Update the tables of the air and calculate the haze. Nothing remains to do without an atmosphere. */
        [[nodiscard]] Result<HazeInputs> add_haze(const FrameBuild& frame) noexcept;

        /** @brief Calculate the image of the whole sky. The environment must be an atmosphere with updated tables. */
        [[nodiscard]] SkyTables add_view(const FrameBuild& frame) const noexcept;

        /** @brief Find the sky in the image. The result is empty if the environment has none. */
        [[nodiscard]] SkyTiles find_sky(const FrameBuild& frame, rdg::TextureRef depth) const noexcept;

        /**
         * @brief Draw the sky into the light of the scene.
         * @param clouds Light of the clouds and the part of the sky behind them that is visible, or null.
         */
        Status
        add(const FrameBuild& frame,
            const SkyTiles&   tiles,
            rdg::TextureRef   depth,
            rdg::TextureRef   clouds,
            rdg::TextureRef   light) noexcept;

    private:
        Status update_tables(const FrameBuild& frame) noexcept;

        /** @brief Add a pass that fills one of the tables. `groups` is zero to read them from the tiles. */
        void add_table(
            const FrameBuild&          frame,
            rdg::GraphName             name,
            rhi::ComputePipelineHandle pipeline,
            rdg::TextureRef            output,
            const Vec3u&               groups,
            rdg::BufferRef             arguments = {}
        ) const noexcept;

    private:
        rhi::Device&               m_device;
        rhi::ComputePipelineHandle m_transmittance_pipeline;
        rhi::ComputePipelineHandle m_scattering_pipeline;
        rhi::ComputePipelineHandle m_view_pipeline;
        rhi::ComputePipelineHandle m_haze;
        rhi::ComputePipelineHandle m_clear;
        rhi::ComputePipelineHandle m_find;
        rhi::ComputePipelineHandle m_sky;
        PersistentTexture          m_transmittance; ///< Created with the first atmosphere.
        PersistentTexture          m_scattering;
        shaders::sky::AirInfo      m_air{}; ///< Shown by the tables.
        shader::BufferRange        m_air_range;
    };

} // namespace wmoge::render::detail
