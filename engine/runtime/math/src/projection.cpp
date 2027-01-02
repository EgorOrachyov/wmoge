// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/projection.hpp>

#include <cmath>
#include <numbers>

namespace wmoge::math {

    namespace {

        Vec2 get_focal_scale(f32 vertical_fov, f32 aspect_ratio) noexcept {
            WG_ASSERT(vertical_fov > 0.0f && vertical_fov < std::numbers::pi_v<f32> && aspect_ratio > 0.0f);
            const f32 focal = 1.0f / std::tan(vertical_fov * 0.5f);
            return {focal / aspect_ratio, focal};
        }

    } // namespace

    Mat4 perspective_infinite(f32 vertical_fov, f32 aspect_ratio, f32 near_distance) noexcept {
        WG_ASSERT(near_distance > 0.0f);
        const Vec2 scale = get_focal_scale(vertical_fov, aspect_ratio);
        return {
            {scale.x, 0.0f, 0.0f, 0.0f},
            {0.0f, scale.y, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f, near_distance},
            {0.0f, 0.0f, -1.0f, 0.0f},
        };
    }

    Mat4 perspective(f32 vertical_fov, f32 aspect_ratio, f32 near_distance, f32 far_distance) noexcept {
        WG_ASSERT(near_distance > 0.0f && near_distance < far_distance);
        const Vec2 scale = get_focal_scale(vertical_fov, aspect_ratio);
        const f32  depth = near_distance / (far_distance - near_distance);
        return {
            {scale.x, 0.0f, 0.0f, 0.0f},
            {0.0f, scale.y, 0.0f, 0.0f},
            {0.0f, 0.0f, depth, depth * far_distance},
            {0.0f, 0.0f, -1.0f, 0.0f},
        };
    }

} // namespace wmoge::math
