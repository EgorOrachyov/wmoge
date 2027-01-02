// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/app/frame_clock.hpp>

#include <algorithm>

namespace wmoge::app {

    void FrameClock::set_frame_limit(u32 frame_limit) noexcept {
        m_interval = frame_limit ? platform::Duration(std::chrono::seconds(1)) / frame_limit : platform::Duration(0);
        m_due      = m_previous + m_interval;
    }

    FrameTime FrameClock::begin_frame() noexcept {
        if (m_count != 0 && m_interval.count() != 0) {
            platform::sleep_until(m_due);
        }

        const platform::TimePoint now = platform::Clock::now();
        const FrameTime           time{
            .index   = m_count,
            .elapsed = m_count ? std::min<platform::Duration>(now - m_previous, MAX_ELAPSED) : platform::Duration(0),
        };

        // Keep the rhythm after a late wake-up, but do not catch up on missed frames.
        const bool is_late = m_count == 0 || now - m_due > m_interval;
        m_due              = (is_late ? now : m_due) + m_interval;
        m_previous         = now;
        ++m_count;
        return time;
    }

} // namespace wmoge::app
