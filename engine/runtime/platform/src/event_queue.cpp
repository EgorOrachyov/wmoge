// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "event_queue_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::platform {

    namespace {

        bool is_motion(EventType type) noexcept {
            return type == EventType::MouseMoved || type == EventType::MouseRawMoved;
        }

    } // namespace

    Status EventQueue::initialize(usize max_events, usize max_text_bytes) noexcept {
        if (max_events == 0) {
            return StatusCode::InvalidArgument;
        }

        for (Buffer& buffer : m_buffers) {
            // The additional slot is reserved for EventsLost.
            WG_TRY(buffer.events.try_reserve(max_events + 1, WG_ALLOC_META("platform events")));
            WG_TRY(buffer.text.try_reserve(max_text_bytes, WG_ALLOC_META("platform event text")));
        }

        m_max_events = max_events;
        return StatusCode::Ok;
    }

    void EventQueue::release() noexcept {
        for (Buffer& buffer : m_buffers) {
            buffer.events.release();
            buffer.text.release();
        }

        m_max_events = 0;
        m_has_lost   = false;
    }

    void EventQueue::push(const Event& event) noexcept {
        if (m_has_lost) {
            return;
        }

        Array<Event>& events          = get_pending().events;
        const usize   merge_threshold = m_max_events - m_max_events / 4;
        if (is_motion(event.type) && events.size() >= merge_threshold && !events.empty()) {
            Event& last = events.back();
            if (last.type == event.type && last.window == event.window) {
                last.time     = event.time;
                last.motion.x = event.motion.x;
                last.motion.y = event.motion.y;
                last.motion.delta_x += event.motion.delta_x;
                last.motion.delta_y += event.motion.delta_y;
                return;
            }
        }

        if (events.size() >= m_max_events) {
            lose(event.time);
            return;
        }

        events.push_back(event);
    }

    void EventQueue::push_file_drop(WindowHandle window, TimePoint time, StringView path) noexcept {
        Buffer& pending = get_pending();
        if (m_has_lost) {
            return;
        }

        const usize offset = pending.text.size();
        if (pending.events.size() >= m_max_events || !pending.text.try_append(path)) {
            lose(time);
            return;
        }

        const Span<char> text = pending.text.as_span().subspan(offset);
        if constexpr (WG_PLATFORM_WINDOWS) {
            std::ranges::replace(text, '\\', '/');
        }

        Event event = make_event(EventType::FileDropped, window, time);
        event.path  = StringView{text.data(), text.size()};
        push(event);
    }

    void EventQueue::discard(WindowHandle window) noexcept {
        Array<Event>& events = get_pending().events;
        const auto    end    = std::remove_if(events.begin(), events.end(), [window](const Event& event) {
            return event.window == window;
        });
        events.resize(static_cast<usize>(end - events.begin()));
    }

    Span<const Event> EventQueue::publish() noexcept {
        const Buffer& published = get_pending();
        if (m_has_lost) {
            get_pending().events.push_back(make_event(EventType::EventsLost, {}, m_lost_time));
        }

        m_has_lost = false;
        m_pending ^= 1;
        get_pending().events.clear();
        get_pending().text.clear();
        return published.events.as_span();
    }

    void EventQueue::lose(TimePoint time) noexcept {
        m_has_lost  = true;
        m_lost_time = time;
    }

} // namespace wmoge::platform
