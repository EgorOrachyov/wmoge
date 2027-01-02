// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "sky_light_internal.hpp"

#include <wmoge/core/profile.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace wmoge::render::detail {

    namespace {

        // Kilometers, the same as in `sky.hlsl`.
        constexpr f32 GROUND_RADIUS   = 6360.0f;
        constexpr f32 AIR_HEIGHT      = 100.0f;
        constexpr f32 AIR_RADIUS      = GROUND_RADIUS + AIR_HEIGHT;
        constexpr f32 RAYLEIGH_HEIGHT = 8.0f;
        constexpr f32 HAZE_HEIGHT     = 1.2f;
        constexpr f32 OZONE_MIDDLE    = 25.0f;
        constexpr f32 OZONE_WIDTH     = 15.0f;
        constexpr f32 HALF_SUN_SIZE   = 0.005f;
        constexpr f32 PI              = std::numbers::pi_v<f32>;

        /** @brief Smallest visible change of the cosine, about the hundredth part of a degree at the horizon. */
        constexpr f32 MIN_CHANGE = 2e-4f;

        [[nodiscard]] Vec3 to_vec3(const Color& color, f32 scale) noexcept {
            return Vec3(color.r, color.g, color.b) * scale;
        }

        [[nodiscard]] Vec3 exp(const Vec3& value) noexcept {
            return {std::exp(value.x), std::exp(value.y), std::exp(value.z)};
        }

        [[nodiscard]] Vec3 divide(const Vec3& value, const Vec3& by) noexcept {
            return {value.x / std::max(by.x, 1e-9f), value.y / std::max(by.y, 1e-9f), value.z / std::max(by.z, 1e-9f)};
        }

        [[nodiscard]] f32 smoothstep(f32 low, f32 high, f32 value) noexcept {
            const f32 part = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
            return part * part * (3.0f - 2.0f * part);
        }

        [[nodiscard]] f32 get_square_above_ground(f32 altitude) noexcept {
            return altitude * (2.0f * GROUND_RADIUS + altitude);
        }

        [[nodiscard]] f32 get_horizon(f32 altitude) noexcept {
            return -std::sqrt(get_square_above_ground(altitude)) / (GROUND_RADIUS + altitude);
        }

        [[nodiscard]] f32 get_distance_to_ground(f32 altitude, f32 cosine) noexcept {
            const f32 along = (GROUND_RADIUS + altitude) * cosine;
            const f32 below = get_square_above_ground(altitude);
            return below / std::max(-along + std::sqrt(std::max(along * along - below, 0.0f)), 1e-6f);
        }

        [[nodiscard]] f32 get_distance_to_space(f32 altitude, f32 cosine) noexcept {
            const f32 along = (GROUND_RADIUS + altitude) * cosine;
            const f32 above = (AIR_HEIGHT - altitude) * (AIR_RADIUS + GROUND_RADIUS + altitude);
            return std::max(-along + std::sqrt(along * along + above), 0.0f);
        }

        [[nodiscard]] f32 get_altitude_after(f32 altitude, f32 cosine, f32 way) noexcept {
            const f32 change =
                get_square_above_ground(altitude) + way * (2.0f * (GROUND_RADIUS + altitude) * cosine + way);
            return std::max(change / (std::sqrt(GROUND_RADIUS * GROUND_RADIUS + change) + GROUND_RADIUS), 0.0f);
        }

        [[nodiscard]] f32 get_cosine_after(f32 altitude, const Vec3& direction, f32 way, const Vec3& to_sun) noexcept {
            const Vec3 place = Vec3(0.0f, GROUND_RADIUS + altitude, 0.0f) + direction * way;
            return math::dot(place, to_sun) / math::length(place);
        }

        /** @brief Return a direction that is `angle` away from the sun, measured on the ground. */
        [[nodiscard]] Vec3 get_direction(f32 cosine, f32 angle) noexcept {
            const f32 side = std::sqrt(std::max(1.0f - cosine * cosine, 0.0f));
            return {side * std::cos(angle), cosine, side * std::sin(angle)};
        }

    } // namespace

    shaders::sky::AirInfo make_air_info(const SkySettings& sky) noexcept {
        // Values of the earth per kilometer
        const f32 haze = std::max(sky.haze_density, 0.0f);
        return {
            .rayleigh        = Vec3(5.802e-3f, 13.558e-3f, 33.1e-3f) * std::max(sky.air_density, 0.0f),
            .haze_scattering = 3.996e-3f * haze,
            .ozone           = Vec3(0.650e-3f, 1.881e-3f, 0.085e-3f) * std::max(sky.ozone_density, 0.0f),
            .haze_absorption = 0.444e-3f * haze,
            .ground_color    = to_vec3(sky.ground_color, 1.0f),
            .haze_anisotropy = 0.8f,
        };
    }

    SkyModel::Air SkyModel::get_air(f32 altitude) const noexcept {
        const f32  haze     = std::exp(-altitude / HAZE_HEIGHT);
        const f32  ozone    = std::max(0.0f, 1.0f - std::abs(altitude - OZONE_MIDDLE) / OZONE_WIDTH);
        const f32  spread   = m_air.haze_scattering * haze;
        const Vec3 rayleigh = m_air.rayleigh * std::exp(-altitude / RAYLEIGH_HEIGHT);
        return {
            .scattering = rayleigh + Vec3(spread),
            .haze       = spread,
            .extinction = rayleigh + Vec3(spread + m_air.haze_absorption * haze) + m_air.ozone * ozone,
        };
    }

    void SkyModel::fill_table() noexcept {
        constexpr u32 STEPS   = 24;
        const f32     horizon = std::sqrt(AIR_HEIGHT * (AIR_RADIUS + GROUND_RADIUS));
        for (u32 y = 0; y < TABLE_HEIGHT; ++y) {
            const f32 rho      = horizon * static_cast<f32>(y) / static_cast<f32>(TABLE_HEIGHT - 1);
            const f32 radius   = std::sqrt(rho * rho + GROUND_RADIUS * GROUND_RADIUS);
            const f32 altitude = std::min(rho * rho / (radius + GROUND_RADIUS), AIR_HEIGHT);
            const f32 shortest = AIR_HEIGHT - altitude;
            for (u32 x = 0; x < TABLE_WIDTH; ++x) {
                const f32 part = static_cast<f32>(x) / static_cast<f32>(TABLE_WIDTH - 1);
                const f32 way  = shortest + part * (rho + horizon - shortest);
                const f32 cosine =
                    way > 0.0f ? (horizon * horizon - rho * rho - way * way) / (2.0f * radius * way) : 1.0f;

                // Steps are shorter around the lowest point, where the air is dense.
                const f32 lowest = std::clamp(-radius * cosine, 0.0f, std::max(way, 0.0f));
                const f32 first  = -std::sqrt(lowest);
                const f32 last   = std::sqrt(std::max(way - lowest, 0.0f));
                f32       begin  = 0.0f;
                Vec3      sum;
                for (u32 i = 0; i < STEPS; ++i) {
                    const f32 place  = first + (last - first) * static_cast<f32>(i + 1) / static_cast<f32>(STEPS);
                    const f32 next   = lowest + place * std::abs(place);
                    const f32 middle = (begin + next) * 0.5f;
                    sum += get_air(get_altitude_after(altitude, std::clamp(cosine, -1.0f, 1.0f), middle)).extinction
                           * (next - begin);
                    begin = next;
                }

                m_transmittance[usize{y} * TABLE_WIDTH + x] = exp(-sum);
            }
        }
    }

    Vec3 SkyModel::get_sun_transmittance(f32 altitude, f32 cosine) const noexcept {
        altitude           = std::clamp(altitude, 0.0f, AIR_HEIGHT);
        const f32 edge     = get_horizon(altitude);
        const f32 visible  = smoothstep(edge - HALF_SUN_SIZE, edge + HALF_SUN_SIZE, cosine);
        const f32 horizon  = std::sqrt(AIR_HEIGHT * (AIR_RADIUS + GROUND_RADIUS));
        const f32 rho      = std::sqrt(get_square_above_ground(altitude));
        const f32 shortest = AIR_HEIGHT - altitude;
        const f32 longest  = rho + horizon;
        const f32 way      = get_distance_to_space(altitude, std::max(cosine, edge));
        const f32 x        = std::clamp((way - shortest) / (longest - shortest), 0.0f, 1.0f) * f32{TABLE_WIDTH - 1};
        const f32 y        = std::clamp(rho / horizon, 0.0f, 1.0f) * f32{TABLE_HEIGHT - 1};

        const u32  left  = std::min(static_cast<u32>(x), TABLE_WIDTH - 2);
        const u32  low   = std::min(static_cast<u32>(y), TABLE_HEIGHT - 2);
        const f32  right = x - static_cast<f32>(left);
        const auto get   = [&](u32 row) {
            const Vec3* const entry = &m_transmittance[usize{row} * TABLE_WIDTH + left];
            return entry[0] * (1.0f - right) + entry[1] * right;
        };
        const f32 up = y - static_cast<f32>(low);
        return (get(low) * (1.0f - up) + get(low + 1) * up) * visible;
    }

    Vec3 SkyModel::get_average_light(f32 sun_cosine) const noexcept {
        constexpr u32                          LEVEL_COUNT = 6;
        constexpr std::array<f32, LEVEL_COUNT> LEVELS      = {0.0f, 2.0f, 6.0f, 15.0f, 40.0f, AIR_HEIGHT - 0.001f};
        constexpr u32                          ROWS        = 4;
        constexpr u32                          COLUMNS     = 4;
        constexpr u32                          STEPS       = 10;
        const Vec3 to_sun(std::sqrt(std::max(1.0f - sun_cosine * sun_cosine, 0.0f)), sun_cosine, 0.0f);

        // Light that was scattered more than once, at a few altitudes
        std::array<Vec3, LEVEL_COUNT> levels;
        for (u32 level = 0; level < LEVEL_COUNT; ++level) {
            const f32 altitude = std::max(LEVELS[level], 0.001f);
            Vec3      second;
            Vec3      again;
            for (u32 i = 0; i < ROWS * COLUMNS; ++i) {
                const f32  cosine = 1.0f - 2.0f * (static_cast<f32>(i / COLUMNS) + 0.5f) / f32{ROWS};
                const Vec3 direction =
                    get_direction(cosine, PI * (static_cast<f32>(i % COLUMNS) + 0.5f) / f32{COLUMNS});
                const bool is_ground = cosine < get_horizon(altitude);
                const f32  end =
                    is_ground ? get_distance_to_ground(altitude, cosine) : get_distance_to_space(altitude, cosine);
                Vec3 passed(1.0f);
                f32  begin = 0.0f;
                for (u32 j = 0; j < STEPS; ++j) {
                    const f32  part   = static_cast<f32>(j + 1) / f32{STEPS};
                    const f32  next   = end * part * part;
                    const f32  way    = (begin + next) * 0.5f;
                    const f32  height = get_altitude_after(altitude, cosine, way);
                    const Air  here   = get_air(height);
                    const Vec3 left   = passed * exp(here.extinction * (begin - next));
                    const Vec3 spread = divide((passed - left) * here.scattering, here.extinction);
                    second += spread * get_sun_transmittance(height, get_cosine_after(altitude, direction, way, to_sun))
                              / (4.0f * PI);
                    again += spread;
                    passed = left;
                    begin  = next;
                }

                if (is_ground) {
                    const f32 local = get_cosine_after(altitude, direction, end, to_sun);
                    second +=
                        passed * get_sun_transmittance(0.0f, local) * m_air.ground_color * (std::max(local, 0.0f) / PI);
                }
            }

            constexpr f32 COUNT = f32{ROWS * COLUMNS};
            levels[level]       = divide(second / COUNT, Vec3(1.0f) - again / COUNT);
        }

        const auto get_multiple = [&](f32 altitude) {
            u32 level = 0;
            while (level + 2 < LEVEL_COUNT && altitude > LEVELS[level + 1]) {
                ++level;
            }

            const f32 part = std::clamp((altitude - LEVELS[level]) / (LEVELS[level + 1] - LEVELS[level]), 0.0f, 1.0f);
            return levels[level] * (1.0f - part) + levels[level + 1] * part;
        };

        // Surfaces get more light from directions in front of them, so these have more samples.
        Vec3 sum;
        for (u32 i = 0; i < ROWS * COLUMNS; ++i) {
            const f32  cosine    = std::sqrt((static_cast<f32>(i / COLUMNS) + 0.5f) / f32{ROWS});
            const Vec3 direction = get_direction(cosine, PI * (static_cast<f32>(i % COLUMNS) + 0.5f) / f32{COLUMNS});
            const f32  angle     = math::dot(direction, to_sun);
            const f32  g         = m_air.haze_anisotropy;
            const f32  base      = 1.0f + g * g - 2.0f * g * angle;
            const f32  haze      = (1.0f - g * g) / (4.0f * PI * base * std::sqrt(base));
            const f32  rayleigh  = 3.0f / (16.0f * PI) * (1.0f + angle * angle);
            const f32  end       = get_distance_to_space(0.001f, cosine);
            Vec3       passed(1.0f);
            f32        begin = 0.0f;
            for (u32 j = 0; j < STEPS; ++j) {
                const f32  part   = static_cast<f32>(j + 1) / f32{STEPS};
                const f32  next   = end * part * part;
                const f32  way    = (begin + next) * 0.5f;
                const f32  height = get_altitude_after(0.001f, cosine, way);
                const Air  here   = get_air(height);
                const Vec3 left   = passed * exp(here.extinction * (begin - next));
                const Vec3 direct = (here.scattering - Vec3(here.haze)) * rayleigh + Vec3(here.haze * haze);
                const Vec3 light =
                    direct * get_sun_transmittance(height, get_cosine_after(0.001f, direction, way, to_sun))
                    + here.scattering * get_multiple(height);
                sum += divide((passed - left) * light, here.extinction);
                passed = left;
                begin  = next;
            }
        }

        return sum / f32{ROWS * COLUMNS};
    }

    void SkyModel::update(const Environment& environment, const DirectionalLight& sun) noexcept {
        const SkySettings& sky = environment.sky;
        const f32          up  = std::clamp(-sun.direction.y, -1.0f, 1.0f);
        m_light.sun_above      = to_vec3(sun.color, sun.intensity);
        m_light.sun_at_ground  = m_light.sun_above;
        m_light.sun_at_clouds  = m_light.sun_above;
        m_light.clear_sky      = to_vec3(environment.ambient_color, environment.ambient_intensity);
        if (sky.mode == SkyMode::Color) {
            m_light.clear_sky = to_vec3(sky.color, sky.intensity);
        } else if (sky.mode == SkyMode::Atmosphere) {
            WG_PROFILE_SCOPE("SkyModel::update");
            const shaders::sky::AirInfo air = make_air_info(sky);
            if (m_sun_cosine > 1.0f || std::memcmp(&air, &m_air, sizeof(air)) != 0) {
                m_air        = air;
                m_sun_cosine = 2.0f;
                fill_table();
            }

            if (std::abs(up - m_sun_cosine) > MIN_CHANGE) {
                m_sun_cosine = up;
                m_average    = get_average_light(up);
            }

            m_light.sun_at_ground = m_light.sun_above * get_sun_transmittance(0.0f, up);
            m_light.sun_at_clouds =
                m_light.sun_above * get_sun_transmittance(std::max(environment.clouds.base_height, 0.0f) * 0.001f, up);
            m_light.clear_sky = m_light.sun_above * m_average;
        }

        // A closed layer spreads the light that it lets through. About half of its height is filled.
        f32 sun_part                  = 1.0f;
        m_light.ambient_above         = m_light.clear_sky;
        const CloudSettings& clouds   = environment.clouds;
        const f32            coverage = std::clamp(clouds.coverage, 0.0f, 1.0f);
        if (sky.mode != SkyMode::None && coverage > 0.0f) {
            const f32  depth   = std::max(clouds.density * clouds.thickness, 0.0f) * 0.5f;
            const f32  passed  = 1.0f / (1.0f + 0.75f * 0.15f * depth);
            const Vec3 covered = (m_light.sun_at_clouds * (std::max(up, 0.0f) / PI) + m_light.clear_sky) * passed;
            sun_part           = 1.0f - coverage;

            m_light.ambient_above = m_light.clear_sky * sun_part + covered * coverage;
        }

        // Without a sky, the light comes evenly from everywhere.
        m_light.ambient_below = m_light.ambient_above;
        if (sky.mode != SkyMode::None) {
            const f32  lit        = sky.mode == SkyMode::Atmosphere ? std::max(up, 0.0f) / PI * sun_part : 0.0f;
            const Vec3 on_ground  = m_light.sun_at_ground * lit + m_light.ambient_above;
            m_light.ambient_below = on_ground * to_vec3(sky.ground_color, 1.0f);
        }
    }

} // namespace wmoge::render::detail
