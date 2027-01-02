// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

namespace wmoge {

    namespace detail {

        template<typename T>
        concept Integer =
            std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char> && !std::same_as<T, wchar_t>
            && !std::same_as<T, char8_t> && !std::same_as<T, char16_t> && !std::same_as<T, char32_t>;

        template<typename T>
        concept UnsignedInteger = Integer<T> && std::unsigned_integral<T>;

    } // namespace detail

    /** @brief Checked arithmetic leaves the output unchanged on failure. */
    template<detail::UnsignedInteger T>
    [[nodiscard]] constexpr bool try_add(T a, T b, T& out_value) noexcept {
        if (b > (std::numeric_limits<T>::max)() - a) {
            return false;
        }
        out_value = static_cast<T>(a + b);
        return true;
    }

    template<detail::UnsignedInteger T>
    [[nodiscard]] constexpr bool try_subtract(T a, T b, T& out_value) noexcept {
        if (b > a) {
            return false;
        }
        out_value = static_cast<T>(a - b);
        return true;
    }

    template<detail::UnsignedInteger T>
    [[nodiscard]] constexpr bool try_multiply(T a, T b, T& out_value) noexcept {
        if (a != 0 && b > (std::numeric_limits<T>::max)() / a) {
            return false;
        }
        out_value = static_cast<T>(a * b);
        return true;
    }

    template<detail::Integer To, detail::Integer From>
    [[nodiscard]] constexpr bool try_narrow(From value, To& out_value) noexcept {
        if (!std::in_range<To>(value)) {
            return false;
        }
        out_value = static_cast<To>(value);
        return true;
    }

} // namespace wmoge
