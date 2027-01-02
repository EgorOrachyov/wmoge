// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>

#include <concepts>
#include <limits>
#include <numbers>
#include <type_traits>

namespace wmoge::math {

    namespace detail {

        /** @brief Nonzero, finite and not subnormal, so the reciprocal is finite. */
        template<std::floating_point T>
        [[nodiscard]] constexpr bool is_normal(T value) noexcept {
            const T magnitude = value < T(0) ? -value : value;
            return magnitude >= (std::numeric_limits<T>::min)() && magnitude <= (std::numeric_limits<T>::max)();
        }

    } // namespace detail

    template<std::floating_point T>
    [[nodiscard]] constexpr T to_radians(T degrees) noexcept {
        return degrees * (std::numbers::pi_v<T> / T(180));
    }

    template<std::floating_point T>
    [[nodiscard]] constexpr T to_degrees(T radians) noexcept {
        return radians * (T(180) / std::numbers::pi_v<T>);
    }

    template<std::floating_point T>
    [[nodiscard]] constexpr T saturate(T value) noexcept {
        return value < T(0) ? T(0) : (value > T(1) ? T(1) : value);
    }

    /** @brief Exact at both ends. Values of t outside 0 to 1 extrapolate. */
    template<std::floating_point T>
    [[nodiscard]] constexpr T lerp(T a, T b, std::type_identity_t<T> t) noexcept {
        return a * (T(1) - t) + b * t;
    }

    /** @brief Position of a value between two different bounds. */
    template<std::floating_point T>
    [[nodiscard]] constexpr T inverse_lerp(T a, T b, std::type_identity_t<T> value) noexcept {
        WG_ASSERT(a != b);
        return (value - a) / (b - a);
    }

    template<std::floating_point T>
    [[nodiscard]] constexpr T remap(T value, T src_min, T src_max, T dst_min, T dst_max) noexcept {
        return lerp(dst_min, dst_max, inverse_lerp(src_min, src_max, value));
    }

    template<std::floating_point T>
    [[nodiscard]] constexpr T smoothstep(T edge0, T edge1, T value) noexcept {
        const T t = saturate(inverse_lerp(edge0, edge1, value));
        return t * t * (T(3) - T(2) * t);
    }

    /** @brief Compare with an absolute tolerance. */
    template<std::floating_point T>
    [[nodiscard]] constexpr bool is_near(T a, T b, std::type_identity_t<T> tolerance) noexcept {
        return a == b || (a < b ? b - a : a - b) <= tolerance;
    }

} // namespace wmoge::math
