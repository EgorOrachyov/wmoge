// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>

#if WG_ENABLE_ASSERTS
    #include <wmoge/core/string_view.hpp>

    #include <source_location>
#endif

namespace wmoge::detail {
#if WG_ENABLE_ASSERTS
    WG_ENGINE_API void debug_break() noexcept;
    WG_ENGINE_API void begin_panic() noexcept;
    [[noreturn]] WG_ENGINE_API void panic(
        StringView           kind,
        StringView           expression,
        StringView           message,
        std::source_location location = std::source_location::current()
    ) noexcept;
#else
    [[noreturn]] WG_ENGINE_API void panic() noexcept;
#endif
} // namespace wmoge::detail

#if WG_ENABLE_ASSERTS
    // Claim the fatal path before evaluating a potentially recursive message.
    #define WG_DETAIL_PANIC(kind, expression, ...)                                                                     \
        (::wmoge::detail::begin_panic(), ::wmoge::detail::panic(kind, expression, ::wmoge::StringView{__VA_ARGS__}))
    #define WG_DEBUG_BREAK() ::wmoge::detail::debug_break()
#else
    #define WG_DETAIL_PANIC(...) ::wmoge::detail::panic()
    #define WG_DEBUG_BREAK()     static_cast<void>(0)
#endif

/** @brief Terminate immediately. Optional diagnostic messages are stripped in Shipping. */
#define WG_PANIC(...)           WG_DETAIL_PANIC("Panic", {}, __VA_ARGS__)
#define WG_UNREACHABLE(...)     WG_DETAIL_PANIC("Unreachable", {}, __VA_ARGS__)
#define WG_NOT_IMPLEMENTED(...) WG_DETAIL_PANIC("Not implemented", {}, __VA_ARGS__)
