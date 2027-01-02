// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/math/mat.hpp>

namespace wmoge::math {

    /** @brief Default camera projection. Depth is 1 at the near distance and approaches 0 at infinity. */
    [[nodiscard]] WG_ENGINE_API Mat4
    perspective_infinite(f32 vertical_fov, f32 aspect_ratio, f32 near_distance) noexcept;

    /** @brief Bounded projection with depth from 1 at the near distance to 0 at the far distance. */
    [[nodiscard]] WG_ENGINE_API Mat4
    perspective(f32 vertical_fov, f32 aspect_ratio, f32 near_distance, f32 far_distance) noexcept;

    /** @brief Parallel projection of a centered box with depth from 1 at the near distance to 0 at the far distance. */
    [[nodiscard]] constexpr Mat4 orthographic(f32 width, f32 height, f32 near_distance, f32 far_distance) noexcept {
        WG_ASSERT(width > 0.0f && height > 0.0f && near_distance < far_distance);
        const f32 depth = 1.0f / (far_distance - near_distance);
        return {
            {2.0f / width, 0.0f, 0.0f, 0.0f},
            {0.0f, 2.0f / height, 0.0f, 0.0f},
            {0.0f, 0.0f, depth, depth * far_distance},
            {0.0f, 0.0f, 0.0f, 1.0f},
        };
    }

} // namespace wmoge::math
