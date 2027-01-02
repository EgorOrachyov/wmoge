// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/event.hpp>

namespace wmoge::platform {

    [[nodiscard]] inline Event make_event(EventType type, WindowHandle window, TimePoint time) noexcept {
        Event event;
        event.type   = type;
        event.window = window;
        event.time   = time;
        return event;
    }

    /**
     * @brief Bounded ordered events. Two buffers keep a published span valid while new events arrive.
     * Near capacity adjacent mouse movement merges. Overflow drops the rest and publishes a final EventsLost.
     */
    class EventQueue {
    public:
        explicit EventQueue(Allocator& allocator) noexcept
            : m_buffers{Buffer{allocator}, Buffer{allocator}} {}

        /** @brief Allocate both buffers. */
        Status initialize(usize max_events, usize max_text_bytes) noexcept;
        void release() noexcept;

        void push(const Event& event) noexcept;

        /** @brief Copy the path and convert native separators. */
        void push_file_drop(WindowHandle window, TimePoint time, StringView path) noexcept;

        /** @brief Remove unpublished events of a window. */
        void discard(WindowHandle window) noexcept;

        [[nodiscard]] bool empty() const noexcept { return get_pending().events.empty() && !m_has_lost; }
        [[nodiscard]] bool has_lost() const noexcept { return m_has_lost; }

        /** @brief Return pending events and start collecting the next set. Valid until the next call. */
        [[nodiscard]] Span<const Event> publish() noexcept;

    private:
        struct Buffer {
            explicit Buffer(Allocator& allocator) noexcept
                : events(allocator),
                  text(allocator) {}

            Array<Event> events;
            Array<char>  text;
        };

        Buffer& get_pending() noexcept { return m_buffers[m_pending]; }
        const Buffer& get_pending() const noexcept { return m_buffers[m_pending]; }
        void lose(TimePoint time) noexcept;

    private:
        Buffer    m_buffers[2];
        usize     m_pending    = 0;
        usize     m_max_events = 0;
        bool      m_has_lost   = false;
        TimePoint m_lost_time;
    };

} // namespace wmoge::platform
