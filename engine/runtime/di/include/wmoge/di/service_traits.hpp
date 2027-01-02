// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <concepts>
#include <type_traits>

namespace wmoge::di {

    /**
     * @brief Stable identity of a service contract. Specialize next to the registration function of its module.
     * NAME must be static, lowercase and prefixed with the module or plugin, e.g. "render.renderer".
     */
    template<typename T>
    struct ServiceTraits;

    namespace detail {

        [[nodiscard]] constexpr bool is_service_name(StringView name) noexcept {
            bool qualified = false;
            char previous  = '.';
            for (const char c : name) {
                const bool letter = c >= 'a' && c <= 'z';
                const bool inner  = (c >= '0' && c <= '9') || c == '_' || c == '.';
                if (!letter && (previous == '.' || !inner)) {
                    return false;
                }
                qualified = qualified || c == '.';
                previous  = c;
            }
            return qualified && previous != '.';
        }

    } // namespace detail

    /** @brief Type with a valid ServiceTraits specialization. */
    template<typename T>
    concept ServiceContract = std::is_class_v<T> && std::same_as<T, std::remove_cv_t<T>> && requires {
        { ServiceTraits<T>::NAME } -> std::convertible_to<StringView>;
        requires detail::is_service_name(ServiceTraits<T>::NAME);
    };

} // namespace wmoge::di
