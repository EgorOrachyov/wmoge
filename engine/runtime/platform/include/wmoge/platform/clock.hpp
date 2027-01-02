// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

#include <chrono>

namespace wmoge::platform {

    using Clock     = std::chrono::steady_clock;
    using Duration  = std::chrono::nanoseconds;
    using TimePoint = std::chrono::time_point<Clock, Duration>;

    [[nodiscard]] constexpr f64 to_seconds(Duration duration) noexcept {
        return std::chrono::duration<f64>(duration).count();
    }

    /** @brief Wait at least until the given time. Use for frame pacing, never for synchronization or in jobs. */
    WG_ENGINE_API void sleep_until(TimePoint time) noexcept;

} // namespace wmoge::platform
