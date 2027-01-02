// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/engine/shaders/sky.generated.hpp>
#include <wmoge/render/render_types.hpp>

#include <array>

namespace wmoge::render::detail {

    /** @brief Light from the sky that the CPU needs before the GPU draws anything. */
    struct SkyLight {
        Vec3 sun_above;     ///< Lux above the air. Also where no air is calculated.
        Vec3 sun_at_ground; ///< Lux.
        Vec3 sun_at_clouds; ///< Lux.
        Vec3 clear_sky;     ///< Nits, the average of the sky without clouds.
        Vec3 ambient_above; ///< Nits from the sky with its clouds.
        Vec3 ambient_below; ///< Nits from the ground.
    };

    [[nodiscard]] shaders::sky::AirInfo make_air_info(const SkySettings& sky) noexcept;

    /**
     * @brief Calculates the average light of the sky in the same way as `sky.hlsl`, only with fewer samples.
     *
     * Reading the result from the GPU would be late by several frames.
     */
    class SkyModel {
    public:
        /** @brief Calculate the light again if anything has changed enough to see it. */
        void update(const Environment& environment, const DirectionalLight& sun) noexcept;

        [[nodiscard]] const SkyLight& get_light() const noexcept { return m_light; }

        /** @brief Return the part of the light from space that arrives at an altitude in kilometers. */
        [[nodiscard]] Vec3 get_sun_transmittance(f32 altitude, f32 cosine) const noexcept;

        /** @brief Return the average light of the clear sky for one lux above the air. */
        [[nodiscard]] Vec3 get_average_light(f32 sun_cosine) const noexcept;

    private:
        static constexpr u32 TABLE_WIDTH  = 64;
        static constexpr u32 TABLE_HEIGHT = 16;

        struct Air {
            Vec3 scattering;
            f32  haze = 0.0f; ///< Part of `scattering`.
            Vec3 extinction;
        };

        [[nodiscard]] Air get_air(f32 altitude) const noexcept;
        void fill_table() noexcept;

    private:
        shaders::sky::AirInfo                        m_air{};
        std::array<Vec3, TABLE_WIDTH * TABLE_HEIGHT> m_transmittance;
        Vec3                                         m_average;           ///< For `m_sun_cosine`.
        f32                                          m_sun_cosine = 2.0f; ///< Impossible, so nothing is calculated yet.
        SkyLight                                     m_light;
    };

} // namespace wmoge::render::detail
