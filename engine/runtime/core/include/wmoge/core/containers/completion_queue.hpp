// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <type_traits>

namespace wmoge {

    /** @brief Storage and optional nonblocking producer notification. */
    template<typename T>
    struct CompletionQueueDesc {
        Allocator& allocator;                        ///< Outlives the queue.
        usize      capacity;                         ///< Maximum reserved plus published completions.
        void*      context                = nullptr; ///< Borrowed by producers until the last publish returns.
        void (*notify)(void*, T) noexcept = nullptr; ///< Runs on the producer with a copy. Never block, submit or poll.
    };

    /** @brief Many producers, one consumer. Retire producers and drain all reservations before destruction. */
    template<typename T>
    class CompletionQueue {
        static_assert(std::is_trivially_copyable_v<T>);

    public:
        CompletionQueue() = default;

        ~CompletionQueue() {
            {
                const std::lock_guard lock(m_mutex);
                WG_VERIFY(!m_reserved && !m_ready && !m_publishing);
            }
            if (m_allocator) {
                m_allocator->deallocate(m_data);
            }
        }

        CompletionQueue(const CompletionQueue&)            = delete;
        CompletionQueue& operator=(const CompletionQueue&) = delete;

        Status initialize(CompletionQueueDesc<T> desc) noexcept {
            WG_VERIFY(!m_allocator);
            if (!desc.capacity) {
                return StatusCode::InvalidArgument;
            }

            m_data = try_allocate_storage<T>(desc.allocator, desc.capacity, WG_ALLOC_META("completion queue"));
            if (!m_data) {
                return StatusCode::OutOfMemory;
            }

            m_allocator = &desc.allocator;
            m_capacity  = desc.capacity;
            m_notify    = desc.notify;
            m_context   = desc.context;
            return StatusCode::Ok;
        }

        [[nodiscard]] bool try_reserve(usize count = 1) noexcept {
            const std::lock_guard lock(m_mutex);
            if (count > m_capacity - m_ready - m_reserved) {
                return false;
            }

            m_reserved += count;
            return true;
        }

        void publish(T value) noexcept {
            std::unique_lock lock(m_mutex);
            WG_VERIFY(m_reserved);
            std::memcpy(m_data + m_tail, std::addressof(value), sizeof(T));
            m_tail = (m_tail + 1) % m_capacity;
            --m_reserved;
            ++m_ready;
            m_wake.notify_one();
            if (m_notify) {
                // Polling can recycle the slot while this producer still owns its notification.
                ++m_publishing;
                lock.unlock();
                m_notify(m_context, value);
                lock.lock();
                if (--m_publishing == 0) {
                    m_wake.notify_one();
                }
            }
        }

        [[nodiscard]] usize poll(Span<T> destination) noexcept {
            const std::lock_guard lock(m_mutex);
            const auto            count = destination.size() < m_ready ? destination.size() : m_ready;
            for (usize i = 0; i < count; ++i) {
                std::memcpy(std::addressof(destination[i]), m_data + m_head, sizeof(T));
                consume();
            }

            return count;
        }

        [[nodiscard]] bool wait(std::chrono::milliseconds timeout) {
            std::unique_lock lock(m_mutex);
            return m_wake.wait_for(lock, timeout, [this] { return m_ready != 0; });
        }

        template<typename Visitor>
        void drain(Visitor&& visitor) {
            std::unique_lock lock(m_mutex);
            for (;;) {
                m_wake.wait(lock, [this] { return m_ready || (!m_reserved && !m_publishing); });
                if (!m_ready) {
                    return;
                }
                alignas(T) byte storage[sizeof(T)];
                auto*           value = static_cast<T*>(std::memcpy(storage, m_data + m_head, sizeof(T)));
                consume();
                lock.unlock();
                visitor(*value);
                lock.lock();
            }
        }

    private:
        void consume() noexcept {
            m_head = (m_head + 1) % m_capacity;
            --m_ready;
        }

    private:
        std::mutex              m_mutex;
        std::condition_variable m_wake;
        Allocator*              m_allocator  = nullptr;
        T*                      m_data       = nullptr;
        usize                   m_capacity   = 0;
        usize                   m_head       = 0;
        usize                   m_tail       = 0;
        usize                   m_reserved   = 0;
        usize                   m_ready      = 0;
        usize                   m_publishing = 0;
        void*                   m_context    = nullptr;
        void (*m_notify)(void*, T) noexcept  = nullptr;
    };

} // namespace wmoge
