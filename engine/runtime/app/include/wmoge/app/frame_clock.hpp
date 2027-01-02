// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/clock.hpp>

namespace wmoge::app {

    struct FrameTime {
        u64                index = 0;  ///< Number of the frame, starting at zero.
        platform::Duration elapsed{0}; ///< Real time since the previous frame, at most FrameClock::MAX_ELAPSED.
    };

    /** @brief Measures the real time between frames and limits the frame rate. Use only one thread. */
    class FrameClock {
    public:
        static constexpr platform::Duration MAX_ELAPSED = std::chrono::milliseconds(100);

        /** @brief Take the limit in frames per second, usually from `AppSettings`. Zero means no limit. */
        explicit FrameClock(u32 frame_limit = 0) noexcept { set_frame_limit(frame_limit); }

        /** @brief Takes effect with the next frame. */
        WG_ENGINE_API void set_frame_limit(u32 frame_limit) noexcept;

        /** @brief Wait until the next frame is due, then return its time. The first frame has no elapsed time. */
        [[nodiscard]] WG_ENGINE_API FrameTime begin_frame() noexcept;

    private:
        platform::TimePoint m_previous; ///< Start of the previous frame.
        platform::TimePoint m_due;      ///< Earliest start of the next frame.
        platform::Duration  m_interval{0};
        u64                 m_count = 0;
    };

} // namespace wmoge::app
