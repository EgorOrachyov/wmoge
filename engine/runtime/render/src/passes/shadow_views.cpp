// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "shadow_views_internal.hpp"

#include <wmoge/math/projection.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::render::detail {

    namespace {

        constexpr f32 NEAR_DISTANCE = 0.02f; ///< Meters. Nothing closer to a light casts a shadow.
        constexpr u32 BORDER        = 4;     ///< Texels around the lit part, which the filter reads.

        /** @brief Objects this far outside a cascade still cast shadows into it. */
        constexpr f32 CASTER_DISTANCE = 500.0f;

        [[nodiscard]] Affine3 make_view_from_world(const LightAxes& axes, const Vec3& position) noexcept {
            Affine3    result;
            const Vec3 rows[3] = {axes.right, axes.up, -axes.forward};
            for (usize i = 0; i < 3; ++i) {
                result[i][0] = rows[i].x;
                result[i][1] = rows[i].y;
                result[i][2] = rows[i].z;
                result[i][3] = -math::dot(rows[i], position);
            }

            return result;
        }

        [[nodiscard]] f32 get_inner_part(u32 size) noexcept {
            return static_cast<f32>(size - 2 * BORDER) / static_cast<f32>(size);
        }

    } // namespace

    LightAxes get_light_axes(const Vec3& direction, const Vec3& up) noexcept {
        Vec3 right = math::cross(direction, up);
        if (math::length_squared(right) < 1e-6f) {
            right =
                math::cross(direction, std::abs(direction.x) < 0.7f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 0.0f, 1.0f));
        }

        right = math::normalize(right);
        return {.right = right, .up = math::cross(right, direction), .forward = direction};
    }

    ShadowView make_light_view(const LightDesc& light, u32 side, u32 size) noexcept {
        constexpr Vec3 SIDES[ShadowCache::MAX_SIDES] = {
            {1.0f, 0.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, -1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f},
            {0.0f, 0.0f, -1.0f},
        };
        const bool      is_spot = light.type == LightType::Spot;
        const LightAxes axes =
            is_spot ? get_light_axes(light.direction, light.up) : get_light_axes(SIDES[side], {0.0f, 1.0f, 0.0f});

        // The lit part leaves space for the filter at the border of the tile.
        const f32  tangent = (is_spot ? std::tan(light.outer_angle) : 1.0f) / get_inner_part(size);
        const f32  angle   = 2.0f * std::atan(tangent);
        ShadowView result{
            .clip_from_world =
                math::perspective_infinite(angle, 1.0f, NEAR_DISTANCE) * make_view_from_world(axes, light.position),
            .frustum    = {},
            .texel_size = 2.0f * tangent / static_cast<f32>(size),
        };
        result.frustum           = math::extract_frustum(result.clip_from_world);
        result.frustum.planes[5] = {
            .normal   = -axes.forward,
            .distance = math::dot(axes.forward, light.position) + light.range,
        };
        return result;
    }

    Sphere get_cascade_bounds(const CascadeCamera& camera, f32 begin, f32 end) noexcept {
        const f32 tangent  = camera.tangent * camera.tangent;
        const f32 distance = std::min((begin + end) * 0.5f * (1.0f + tangent), end);
        return {
            .center = camera.position + camera.forward * distance,
            .radius = std::sqrt((end - distance) * (end - distance) + end * end * tangent),
        };
    }

    f32 get_cascade_end(u32 cascade, u32 cascade_count, f32 shadow_distance) noexcept {
        // Between equal sizes on screen and equal distances.
        constexpr f32 FIRST_DISTANCE = 0.5f;
        constexpr f32 WEIGHT         = 0.8f;
        const f32     part           = static_cast<f32>(cascade + 1) / static_cast<f32>(cascade_count);
        const f32     logarithmic    = FIRST_DISTANCE * std::pow(shadow_distance / FIRST_DISTANCE, part);
        return std::lerp(shadow_distance * part, logarithmic, WEIGHT);
    }

    ShadowView make_cascade_view(const Sphere& bounds, const Vec3& direction, u32 size) noexcept {
        // Steps of the radius hide rounding errors, which would change the size of the texels.
        const f32       radius = std::ceil(bounds.radius * 16.0f) / 16.0f;
        const f32       width  = 2.0f * radius / get_inner_part(size);
        const f32       texel  = width / static_cast<f32>(size);
        const LightAxes axes   = get_light_axes(direction, {0.0f, 1.0f, 0.0f});
        const auto      snap   = [&](const Vec3& axis) {
            const f32 place = math::dot(axis, bounds.center);
            return axis * (std::floor(place / texel) * texel - place);
        };
        const Vec3 center   = bounds.center + snap(axes.right) + snap(axes.up);
        const f32  distance = radius + CASTER_DISTANCE;
        ShadowView result{
            .clip_from_world = math::orthographic(width, width, 0.0f, distance + radius)
                               * make_view_from_world(axes, center - direction * distance),
            .frustum         = {},
            .texel_size      = texel,
        };
        result.frustum = math::extract_frustum(result.clip_from_world);
        return result;
    }

    shaders::scene::ShadowTile
    make_shadow_tile(const ShadowView& view, const AtlasTile& tile, u32 atlas_size) noexcept {
        const auto size = static_cast<f32>(atlas_size);
        return {
            .clip_from_world = view.clip_from_world,
            .offset          = {static_cast<f32>(tile.x) / size, static_cast<f32>(tile.y) / size},
            .scale           = static_cast<f32>(tile.size) / size,
            .texel_size      = view.texel_size,
        };
    }

} // namespace wmoge::render::detail
