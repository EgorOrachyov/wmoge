// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/panic.hpp>

#if WG_ENABLE_ASSERTS
    #include <atomic>

namespace wmoge::detail {
    WG_ENGINE_API void report_ensure(
        StringView           expression,
        StringView           message,
        std::source_location location = std::source_location::current()
    ) noexcept;
} // namespace wmoge::detail
#endif

/** @brief Check a required condition exactly once in every build. */
#define WG_VERIFY(condition, ...)                                                                                      \
    do {                                                                                                               \
        if (!static_cast<bool>(condition)) [[unlikely]] {                                                              \
            WG_DETAIL_PANIC("Verification failed", #condition, __VA_ARGS__);                                           \
        }                                                                                                              \
    } while (false)

#if WG_ENABLE_ASSERTS
    /** @brief Check a diagnostic invariant. Never put required work in the condition. */
    #define WG_ASSERT(condition, ...)                                                                                  \
        do {                                                                                                           \
            if (!static_cast<bool>(condition)) [[unlikely]] {                                                          \
                WG_DETAIL_PANIC("Assertion failed", #condition, __VA_ARGS__);                                          \
            }                                                                                                          \
        } while (false)

    /** @brief Return the condition and report only the first failure at this site. */
    #define WG_ENSURE(condition, ...)                                                                                  \
        (static_cast<bool>(condition)                                                                                  \
             ? true                                                                                                    \
             : ([]() noexcept {                                                                                        \
                   static std::atomic_flag reported;                                                                   \
                   return !reported.test_and_set(std::memory_order_relaxed);                                           \
               }()                                                                                                     \
                    ? (::wmoge::detail::report_ensure(#condition, ::wmoge::StringView{__VA_ARGS__}), false)            \
                    : false))
#else
    #define WG_ASSERT(...)            static_cast<void>(0)
    #define WG_ENSURE(condition, ...) static_cast<bool>(condition)
#endif
