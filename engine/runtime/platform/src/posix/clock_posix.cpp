// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/clock.hpp>

#include <time.h>

namespace wmoge::platform {

    void sleep_until(TimePoint time) noexcept {
        for (TimePoint now = Clock::now(); now < time; now = Clock::now()) {
            const auto     remaining = time - now;
            const auto     seconds   = std::chrono::duration_cast<std::chrono::seconds>(remaining);
            const timespec duration{
                .tv_sec  = static_cast<time_t>(seconds.count()),
                .tv_nsec = static_cast<long>((remaining - seconds).count()),
            };
            nanosleep(&duration, nullptr);
        }
    }

} // namespace wmoge::platform
