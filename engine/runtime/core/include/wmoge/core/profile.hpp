// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_PROFILING
    #if !WG_USE_TRACY || !defined(TRACY_ENABLE) || !defined(TRACY_ON_DEMAND)
        #error WMOGE profiling requires the on-demand Tracy client
    #endif

    #include <tracy/Tracy.hpp>

    #include <cstdint>
    #include <type_traits>

namespace wmoge::detail {

    consteval const char* profile_name(const char* name) {
        return name;
    }

    template<typename T>
    inline void profile_value(const char* name, T value) noexcept {
        static_assert(std::is_arithmetic_v<T>);
        if constexpr (std::is_integral_v<T> && (std::is_signed_v<T> || sizeof(T) < sizeof(std::uint64_t))) {
            ::tracy::Profiler::PlotData(name, static_cast<std::int64_t>(value));
        } else if constexpr (std::is_same_v<T, float>) {
            ::tracy::Profiler::PlotData(name, value);
        } else {
            ::tracy::Profiler::PlotData(name, static_cast<double>(value));
        }
    }

} // namespace wmoge::detail

/**
 * @brief Keep each zone alive to the end of its lexical scope. Use static names and one zone per line.
 * Thread names are copied and may be dynamic.
 */
    #define WG_PROFILE_FUNCTION()         ZoneNamed(TracyConcat(wg_profile_zone_, __LINE__), true)
    #define WG_PROFILE_SCOPE(name)        ZoneNamedN(TracyConcat(wg_profile_zone_, __LINE__), (name), true)
    #define WG_PROFILE_FRAME()            FrameMark
    #define WG_PROFILE_THREAD(name)       ::tracy::SetThreadName(name)
    #define WG_PROFILE_VALUE(name, value) ::wmoge::detail::profile_value(::wmoge::detail::profile_name(name), (value))
#else
    #define WG_PROFILE_FUNCTION()         ((void)0)
    #define WG_PROFILE_SCOPE(name)        ((void)0)
    #define WG_PROFILE_FRAME()            ((void)0)
    #define WG_PROFILE_THREAD(name)       ((void)0)
    #define WG_PROFILE_VALUE(name, value) ((void)0)
#endif
