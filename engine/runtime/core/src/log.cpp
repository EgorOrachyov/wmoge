// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>

#include <wmoge/core/emergency.hpp>
#include <wmoge/core/memory/memory_utils.hpp>

#include <memory>
#include <mutex>
#include <utility>

namespace wmoge {

    constinit LogCategory LOG_CORE{"Core"};

    namespace log {

        namespace {

            using detail::Record;

            struct Queue {
                std::mutex       mutex;
                Allocator*       allocator = nullptr;
                LogSink*         sink      = nullptr;
                Record*          records   = nullptr;
                usize            capacity  = 0;
                usize            head      = 0;
                usize            ready     = 0;
                std::atomic<u64> dropped{0};
            };

            constinit Queue   queue;
            thread_local bool in_sink = false;

        } // namespace

        Status initialize(LogDesc desc) noexcept {
            WG_VERIFY(!queue.records);
            if (!desc.capacity) {
                return StatusCode::InvalidArgument;
            }

            auto* records = try_allocate_storage<Record>(desc.allocator, desc.capacity, WG_ALLOC_META("log records"));
            if (!records) {
                return StatusCode::OutOfMemory;
            }

            queue.allocator = &desc.allocator;
            queue.sink      = &desc.sink;
            queue.capacity  = desc.capacity;
            queue.records   = records;
            queue.dropped.store(0, std::memory_order_relaxed);
            return StatusCode::Ok;
        }

        bool detail::accepting(LogLevel level) noexcept {
            return !in_sink && (level == LogLevel::Error || queue.records != nullptr);
        }

        void detail::submit(const Record& record) noexcept {
            if (!queue.records) {
                if (record.level == LogLevel::Error) {
                    report_emergency({record.text, record.size});
                }

                return;
            }

            const std::unique_lock lock(queue.mutex, std::try_to_lock);
            if (!lock.owns_lock() || queue.ready == queue.capacity) {
                queue.dropped.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            std::construct_at(queue.records + (queue.head + queue.ready) % queue.capacity, record);
            ++queue.ready;
        }

        u64 dropped_messages() noexcept {
            return queue.dropped.load(std::memory_order_relaxed);
        }

        void flush() noexcept {
            WG_VERIFY(!in_sink);
            usize remaining;
            {
                const std::lock_guard lock(queue.mutex);
                remaining = queue.ready;
            }

            while (remaining) {
                Record record;
                {
                    const std::lock_guard lock(queue.mutex);
                    auto*                 item = queue.records + queue.head;
                    record                     = *item;
                    std::destroy_at(item);
                    queue.head = (queue.head + 1) % queue.capacity;
                    --queue.ready;
                }

                in_sink = true;
                queue.sink->write({
                    record.level,
                    record.category,
                    {record.text, record.size},
#if WG_ENABLE_NON_RETAIL
                    record.location,
#endif
                });
                in_sink = false;
                --remaining;
            }
        }

        void shutdown() noexcept {
            if (!queue.records) {
                return;
            }

            flush();
            auto* storage = std::exchange(queue.records, nullptr);
            queue.allocator->deallocate(storage);
            queue.allocator = nullptr;
            queue.sink      = nullptr;
            queue.capacity = queue.head = 0;
        }

    } // namespace log

} // namespace wmoge
