// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <algorithm>

namespace wmoge::world {

    /** @brief World data with the time of the current frame. Programs without `runtime` may leave it empty. */
    struct WorldTime {
        static constexpr StringView NAME = "wmoge.world.WorldTime";

        f64 time            = 0.0;  ///< Seconds since the start of the world, including the step of `logic`.
        f32 real_delta_time = 0.0f; ///< Seconds since the previous frame, regardless of pause and speed.
        f32 tick_fraction   = 0.0f; ///< Part of a tick that has passed since the last one, below one.
    };

    /** @brief Size and limit of the simulation steps. */
    struct TickDesc {
        f64 length        = 1.0 / 60.0; ///< Seconds.
        u32 max_per_frame = 4;
    };

    /** @brief What a world does in one frame. */
    struct WorldStep {
        f32 delta_time   = 0.0f; ///< Seconds that passed in the world.
        u32 tick_count   = 0;    ///< Simulation steps to run.
        u64 first_tick   = 0;    ///< Number of the first of them.
        f32 dropped_time = 0.0f; ///< Seconds lost because the frame took too long.
    };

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

        /** @brief Begin a frame. Time that does not fill a simulation step is kept for the next frame. */
        WorldStep advance(f64 real_seconds, const TickDesc& ticks) noexcept {
            WG_VERIFY(real_seconds >= 0.0 && ticks.length > 0.0 && ticks.max_per_frame, "Invalid time step");
            const f64 scaled  = m_is_paused ? 0.0 : real_seconds * static_cast<f64>(m_time_scale);
            const f64 seconds = (std::min)(scaled, ticks.length * ticks.max_per_frame);
            m_time += seconds;
            m_remaining_time += seconds;

            WorldStep step{
                .delta_time   = static_cast<f32>(seconds),
                .tick_count   = (std::min)(static_cast<u32>(m_remaining_time / ticks.length), ticks.max_per_frame),
                .first_tick   = m_tick_count,
                .dropped_time = static_cast<f32>(scaled - seconds),
            };
            m_tick_count += step.tick_count;
            m_remaining_time = (std::max)(m_remaining_time - step.tick_count * ticks.length, 0.0);
            return step;
        }

        /** @brief Return the time since the last simulation step in seconds. */
        [[nodiscard]] f64 get_remaining_time() const noexcept { return m_remaining_time; }

        [[nodiscard]] f64 get_time() const noexcept { return m_time; }
        [[nodiscard]] u64 get_tick_count() const noexcept { return m_tick_count; }

    private:
        static constexpr f32 MAX_TIME_SCALE = 1000.0f;

        f64  m_time           = 0.0; ///< Seconds since the start of the world.
        f64  m_remaining_time = 0.0; ///< Seconds that no simulation step has covered yet.
        u64  m_tick_count     = 0;
        f32  m_time_scale     = 1.0f;
        bool m_is_paused      = false;
    };

} // namespace wmoge::world
