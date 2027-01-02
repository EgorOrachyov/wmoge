// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/clock.hpp>

#include "windows/native_windows_internal.hpp"

namespace wmoge::platform {

    void sleep_until(TimePoint time) noexcept {
        TimePoint now = Clock::now();
        if (now >= time) {
            return;
        }

        const HANDLE timer =
            CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        while (now < time) {
            // Negative due times are relative and count 100 ns intervals.
            LARGE_INTEGER due{};
            due.QuadPart = -((time - now).count() + 99) / 100;
            if (timer == nullptr || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)
                || WaitForSingleObject(timer, INFINITE) != WAIT_OBJECT_0) {
                Sleep(1);
            }

            now = Clock::now();
        }

        if (timer != nullptr) {
            CloseHandle(timer);
        }
    }

} // namespace wmoge::platform
