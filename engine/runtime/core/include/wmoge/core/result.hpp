// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/panic.hpp>
#include <wmoge/core/status.hpp>

#include <memory>
#include <type_traits>
#include <utility>

namespace wmoge {
    namespace detail {
        template<typename T>
        inline constexpr bool IS_RESULT = false;

        template<typename T>
        concept ResultValue = std::is_object_v<T> && !std::is_array_v<T> && !std::is_same_v<std::remove_cv_t<T>, Status>
                              && !std::is_same_v<std::remove_cv_t<T>, StatusCode> && !IS_RESULT<std::remove_cv_t<T>>;
    } // namespace detail

    /** @brief Owns an inline value on success. A failure carries only its status. */
    template<detail::ResultValue T>
    class [[nodiscard]] Result {
    public:
        constexpr Result(Status failure) noexcept
            : m_status(failure) {
            if (failure.is_ok()) {
                WG_PANIC("Successful Result requires a value");
            }
        }

        constexpr Result(StatusCode failure) noexcept
            : Result(Status{failure}) {}

        constexpr Result(const T& value) noexcept(std::is_nothrow_copy_constructible_v<T>)
            requires std::is_copy_constructible_v<T>
            : m_value(value) {}

        constexpr Result(T&& value) noexcept(std::is_nothrow_move_constructible_v<T>)
            requires std::is_move_constructible_v<T>
            : m_value(std::move(value)) {}

        constexpr ~Result() {
            if (is_ok()) {
                std::destroy_at(std::addressof(m_value));
            }
        }

        constexpr Result(const Result& other) noexcept(std::is_nothrow_copy_constructible_v<T>)
            requires std::is_copy_constructible_v<T>
            : m_status(other.m_status) {
            if (is_ok()) {
                std::construct_at(std::addressof(m_value), other.m_value);
            }
        }

        constexpr Result(Result&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
            requires std::is_move_constructible_v<T>
            : m_status(other.m_status) {
            if (is_ok()) {
                std::construct_at(std::addressof(m_value), std::move(other.m_value));
            }
        }

        Result& operator=(const Result&) = delete;
        Result& operator=(Result&&)      = delete;

        constexpr explicit operator bool() const noexcept { return is_ok(); }
        [[nodiscard]] constexpr bool is_ok() const noexcept { return m_status.is_ok(); }
        [[nodiscard]] constexpr bool is_error() const noexcept { return m_status.is_error(); }
        [[nodiscard]] constexpr Status status() const noexcept { return m_status; }

        /** @brief Borrow the contained value for the lifetime of this successful result. */
        [[nodiscard]] constexpr T& value() & noexcept {
            if (is_error()) {
                WG_PANIC("Cannot access a failed Result");
            }
            return m_value;
        }

        [[nodiscard]] constexpr const T& value() const& noexcept {
            if (is_error()) {
                WG_PANIC("Cannot access a failed Result");
            }
            return m_value;
        }

        [[nodiscard]] constexpr T&& value() && noexcept { return std::move(value()); }
        [[nodiscard]] constexpr const T&& value() const&& noexcept { return std::move(value()); }

    private:
        Status m_status;

        union {
            T m_value;
        };
    };

    namespace detail {
        template<ResultValue T>
        inline constexpr bool IS_RESULT<Result<T>> = true;
    } // namespace detail
} // namespace wmoge
