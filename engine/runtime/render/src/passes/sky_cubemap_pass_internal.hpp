// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "cloud_pass_internal.hpp"
#include "sky_pass_internal.hpp"

namespace wmoge::render::detail {

    /**
     * @brief Draws the sky, the clouds and the ground into a cubemap that smooth surfaces mirror.
     *
     * After a change, a second cubemap is filled over several frames and then replaces the visible one.
     */
    class SkyCubemapPass {
    public:
        explicit SkyCubemapPass(rhi::Device& device) noexcept
            : m_device(device) {}
        ~SkyCubemapPass();

        SkyCubemapPass(const SkyCubemapPass&)            = delete;
        SkyCubemapPass& operator=(const SkyCubemapPass&) = delete;

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return whether the environment has a sky to mirror. */
        [[nodiscard]] static bool is_visible(const Environment& environment) noexcept;

        /**
         * @brief Continue the update, or begin one if the sky has changed. Call it after the clouds have their noise.
         * @param is_cut Finish the update in this frame.
         * @return The cubemap, or null without a sky.
         */
        [[nodiscard]] Result<const PersistentTexture*>
        add(const FrameBuild& frame, const SkyPass& sky, const CloudPass& clouds, bool is_cut) noexcept;

    private:
        static constexpr u32 SIZE      = 64;
        static constexpr u32 MIP_COUNT = 5; ///< Also in `cells.hlsl`.

        /** @brief Everything that changes the image. */
        struct Contents {
            SkySettings   sky;
            CloudSettings clouds;
            Vec3          sun_direction;
            Vec3          sun_light; ///< Lux above the air.
            Vec3          ambient;   ///< Nits from above.
            Vec3          ground;    ///< Nits.
            Vec2          cloud_place;
            f32           altitude      = 0.0f; ///< Kilometers.
            u32           texture       = 0;    ///< Changes when more of an image has been loaded.
            u32           weather_map   = 0;
            bool          is_atmosphere = false;
            bool          has_clouds    = false;
        };

        struct Cubemap {
            PersistentTexture      texture;
            rhi::TextureViewHandle mips[MIP_COUNT]; ///< To write them. They end with the texture.
        };

        [[nodiscard]] static bool has_changed(const Contents& old, const Contents& now) noexcept;
        Status create_textures() noexcept;
        void draw(const FrameBuild& frame, const SkyPass& sky, const CloudPass& clouds) const noexcept;
        void blur(const FrameBuild& frame, const Cubemap& target, u32 mip) const noexcept;

    private:
        rhi::Device&               m_device;
        rhi::ComputePipelineHandle m_draw;
        rhi::ComputePipelineHandle m_blur;
        PersistentTexture          m_sharp; ///< Source of all mips. Created with the first sky.
        Cubemap                    m_cubemaps[2];
        Contents                   m_contents; ///< Of the last image that was begun.
        u32                        m_visible  = 0;
        u32                        m_next_mip = MIP_COUNT; ///< To fill next. At the end, nothing remains to do.
        bool                       m_is_empty = true;      ///< No cubemap has been finished yet.
    };

} // namespace wmoge::render::detail
