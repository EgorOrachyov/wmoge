// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/color.hpp>
#include <wmoge/math/vec.hpp>

namespace wmoge::debug_draw {

    /** @brief What happens to parts behind other objects. */
    enum class DepthMode : u8 {
        Dimmed, ///< Show them faintly.
        Tested, ///< Hide them.
        Always, ///< Ignore other objects.
    };

    struct DrawStyle {
        ColorSrgb8 color         = {255, 255, 255, 255};
        f32        width         = 1.5f;  ///< Of lines in pixels, the same at every distance.
        bool       fill          = false; ///< Add transparent surfaces to closed shapes.
        DepthMode  depth         = DepthMode::Dimmed;
        f32        duration      = 0.0f;  ///< Seconds of world time to stay visible.
        bool       is_pixel_size = false; ///< Sizes are pixels on the screen, for lines, axes and single shapes.
    };

    struct DebugLine {
        Vec3       start;
        Vec3       end; ///< With `is_pixel_size`, its distance from the start is in pixels.
        ColorSrgb8 color;
        f32        width         = 0.0f; ///< Pixels.
        DepthMode  depth         = DepthMode::Dimmed;
        bool       is_pixel_size = false;
    };

    /** @brief Form of a shape before its transform. Its parts at z = -1 are scaled by DebugShape::taper. */
    enum class ShapeKind : u8 {
        Box,        ///< All coordinates from -1 to 1. A frustum with taper.
        Sphere,     ///< Radius one.
        Hemisphere, ///< Radius one, half with positive z.
        Cylinder,   ///< Radius one around the z axis from -1 to 1. A cone with taper.
        Circle,     ///< Radius one in the plane z = 0.
        Count,
    };

    struct DebugShape {
        Affine3    world_from_shape; ///< With `is_pixel_size`, sizes around the center are in pixels.
        ColorSrgb8 color;
        f32        width         = 0.0f; ///< Of the outline in pixels.
        f32        taper         = 1.0f; ///< Relative size of the end at z = -1. Only for boxes and cylinders.
        ShapeKind  kind          = ShapeKind::Box;
        DepthMode  depth         = DepthMode::Dimmed;
        bool       is_filled     = false;
        bool       is_pixel_size = false;
    };

    /** @brief Text of ASCII letters, facing the camera with a fixed size. */
    struct DebugText {
        static constexpr usize MAX_SIZE = 63;

        Vec3                  position;
        ColorSrgb8            color;
        DepthMode             depth = DepthMode::Dimmed;
        FixedString<MAX_SIZE> text;
    };

} // namespace wmoge::debug_draw
