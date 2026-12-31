// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::world {

    /** @brief Time of one world. Drawing and other worlds continue while it is paused. */
    class WorldClock {
    public:
        void set_paused(bool is_paused) noexcept { m_is_paused = is_paused; }

        /** @brief Set the speed, where one is normal. Zero stops the time as well. */
        void set_time_scale(f32 scale) noexcept {
            WG_VERIFY(scale >= 0.0f && scale <= MAX_TIME_SCALE, "The time scale is out of range");
            m_time_scale = scale;
        }

        [[nodiscard]] bool is_paused() const noexcept { return m_is_paused; }
        [[nodiscard]] f32 get_time_scale() const noexcept { return m_time_scale; }

        /** @brief Return the world time that passes during a period of real time. */
        [[nodiscard]] f32 scale(f32 real_seconds) const noexcept {
            return m_is_paused ? 0.0f : real_seconds * m_time_scale;
        }

        /** @brief Begin a simulation step and return its number. */
        u64 begin_tick(f32 seconds) noexcept {
            m_time += static_cast<f64>(seconds);
            return m_tick_count++;
        }

        [[nodiscard]] f64 get_time() const noexcept { return m_time; }
        [[nodiscard]] u64 get_tick_count() const noexcept { return m_tick_count; }

    private:
        static constexpr f32 MAX_TIME_SCALE = 1000.0f;

        f64  m_time       = 0.0; ///< Seconds since the start of the world.
        u64  m_tick_count = 0;
        f32  m_time_scale = 1.0f;
        bool m_is_paused  = false;
    };

} // namespace wmoge::world
