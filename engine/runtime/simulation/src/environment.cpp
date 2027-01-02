// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/export.hpp>
#include <wmoge/simulation/rendering.hpp>

#include <algorithm>

namespace wmoge::simulation {

    namespace {

        /** @brief Blends values of two environments. */
        struct Mixer {
            f32 weight = 0.0f; ///< Of the second one.

            void operator()(f32& value, f32 other) const noexcept { value += (other - value) * weight; }

            void operator()(Color& value, const Color& other) const noexcept {
                (*this)(value.r, other.r);
                (*this)(value.g, other.g);
                (*this)(value.b, other.b);
                (*this)(value.a, other.a);
            }

            /** @brief Change a value that cannot be mixed in the middle. */
            template<typename T>
            void take(T& value, const T& other) const noexcept {
                value = weight >= 0.5f ? other : value;
            }
        };

        void mix_sky(render::SkySettings& value, const render::SkySettings& other, const Mixer& mix) noexcept {
            mix.take(value.mode, other.mode);
            mix(value.color, other.color);
            mix(value.intensity, other.intensity);
            mix.take(value.texture, other.texture);
            mix(value.air_density, other.air_density);
            mix(value.haze_density, other.haze_density);
            mix(value.ozone_density, other.ozone_density);
            mix(value.ground_color, other.ground_color);
            mix(value.sun_size, other.sun_size);
            mix.take(value.sun_texture, other.sun_texture);
            mix.take(value.stars, other.stars);
            mix(value.star_intensity, other.star_intensity);
            value.star_rotation = math::slerp(value.star_rotation, other.star_rotation, mix.weight);
        }

        void mix_clouds(render::CloudSettings& value, render::CloudSettings other, const Mixer& mix) noexcept {
            // New clouds do not change their shape while they appear.
            const f32 coverage = value.coverage;
            if (coverage <= 0.0f) {
                value          = other;
                value.coverage = coverage;
            } else if (other.coverage <= 0.0f) {
                other          = value;
                other.coverage = 0.0f;
            }

            mix(value.coverage, other.coverage);
            mix(value.density, other.density);
            mix(value.base_height, other.base_height);
            mix(value.thickness, other.thickness);
            mix.take(value.weather_map, other.weather_map);
            mix.take(value.weather_size, other.weather_size);
        }

        void mix_fog(render::HeightFog& value, render::HeightFog other, const Mixer& mix) noexcept {
            const f32 density = value.density;
            if (density <= 0.0f) {
                value         = other;
                value.density = density;
            } else if (other.density <= 0.0f) {
                other         = value;
                other.density = 0.0f;
            }

            mix(value.density, other.density);
            mix(value.base_height, other.base_height);
            mix(value.falloff, other.falloff);
            mix(value.albedo, other.albedo);
            mix(value.anisotropy, other.anisotropy);
            mix(value.max_distance, other.max_distance);
        }

    } // namespace

    render::Environment
    mix_environments(const render::Environment& first, const render::Environment& second, f32 weight) noexcept {
        const Mixer         mix{.weight = std::clamp(weight, 0.0f, 1.0f)};
        render::Environment result = first;
        mix(result.ambient_color, second.ambient_color);
        mix(result.ambient_intensity, second.ambient_intensity);
        mix_sky(result.sky, second.sky, mix);
        mix_clouds(result.clouds, second.clouds, mix);
        mix_fog(result.height_fog, second.height_fog, mix);

        // Opposite directions have no middle, so the wind keeps blowing in one of them.
        render::WindSettings& wind      = result.wind;
        const Vec3            direction = wind.direction + (second.wind.direction - wind.direction) * mix.weight;
        if (math::length(direction) > 0.01f) {
            wind.direction = math::normalize(direction);
        } else {
            mix.take(wind.direction, second.wind.direction);
        }

        mix(wind.speed, second.wind.speed);
        mix(wind.gust_strength, second.wind.gust_strength);
        mix(wind.gust_scale, second.wind.gust_scale);
        return result;
    }

} // namespace wmoge::simulation
