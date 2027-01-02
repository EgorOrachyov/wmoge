// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/color.hpp>

#include <cmath>

namespace wmoge::math {

    // IEC 61966-2-1 transfer functions.
    namespace {

        f32 decode(u8 value) noexcept {
            const f32 encoded = static_cast<f32>(value) / 255.0f;
            return encoded <= 0.04045f ? encoded / 12.92f : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
        }

        u8 quantize(f32 value) noexcept {
            const f32 clamped = value > 0.0f ? (value < 1.0f ? value : 1.0f) : 0.0f;
            return static_cast<u8>(clamped * 255.0f + 0.5f);
        }

        u8 encode(f32 value) noexcept {
            return quantize(value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f);
        }

    } // namespace

    Color to_linear(ColorSrgb8 color) noexcept {
        return {decode(color.r), decode(color.g), decode(color.b), static_cast<f32>(color.a) / 255.0f};
    }

    ColorSrgb8 to_srgb8(const Color& color) noexcept {
        return {encode(color.r), encode(color.g), encode(color.b), quantize(color.a)};
    }

} // namespace wmoge::math
