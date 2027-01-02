// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

#include <type_traits>

namespace wmoge {

    /** @brief Linear color with Rec. 709 primaries and straight alpha. Blend and light in this form. */
    struct Color {
        constexpr bool operator==(const Color&) const noexcept = default;

        f32 r = 0.0f;
        f32 g = 0.0f;
        f32 b = 0.0f;
        f32 a = 1.0f; ///< Linear coverage, opaque by default.
    };

    /** @brief Stored color with sRGB-encoded RGB and linear alpha. */
    struct ColorSrgb8 {
        constexpr bool operator==(const ColorSrgb8&) const noexcept = default;

        u8 r = 0;
        u8 g = 0;
        u8 b = 0;
        u8 a = 255; ///< Linear coverage, opaque by default.
    };

    static_assert(sizeof(Color) == 16 && alignof(Color) == 4 && sizeof(ColorSrgb8) == 4 && alignof(ColorSrgb8) == 1);
    static_assert(std::is_trivially_copyable_v<Color> && std::is_standard_layout_v<Color>);
    static_assert(std::is_trivially_copyable_v<ColorSrgb8> && std::is_standard_layout_v<ColorSrgb8>);

} // namespace wmoge

namespace wmoge::math {

    [[nodiscard]] WG_ENGINE_API Color to_linear(ColorSrgb8 color) noexcept;

    /** @brief Clamp to the representable range and round to nearest. NaN becomes zero. */
    [[nodiscard]] WG_ENGINE_API ColorSrgb8 to_srgb8(const Color& color) noexcept;

} // namespace wmoge::math
