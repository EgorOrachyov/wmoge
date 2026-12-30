// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "io_scheduler_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>

namespace wmoge::io::detail {

    namespace {

        constexpr usize REQUEST_PAGE_SIZE = 64 * 1'024;
        constexpr usize THREAD_STACK_SIZE = 256 * 1'024;
        constexpr u32   MIN_THREADS       = 2;
        constexpr u32   MAX_THREADS       = 64;

        /** @brief Seconds of unused byte rate that later work may catch up on. */
        constexpr f64 MAX_BUDGET_TIME = 0.1;

        /**
         * @brief Identify a native file for write ordering. ASCII case is ignored, because the file system may ignore it.
         * A collision only serializes unrelated files.
         */
        [[nodiscard]] u64 get_path_key(const Location& location) noexcept {
            constexpr u64 OFFSET = 14'695'981'039'346'656'037u;
            constexpr u64 PRIME  = 1'099'511'628'211u;

            u64        hash = OFFSET;
            const auto add  = [&](StringView text) {
                for (const char c : text) {
                    const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
                    hash             = (hash ^ static_cast<u8>(lower)) * PRIME;
                }
            };
            add(location.root->folder);
            add("/");
            add(location.location);
            return hash;
        }

    } // namespace

    void RequestList::insert(RequestState& request) noexcept {
        // Most requests are the newest. A replacement that waited for its predecessor is usually the oldest.
        RequestState* before = m_last;
        if (m_first && request.sequence < m_first->sequence) {
            before = nullptr;
        }

        while (before && before->sequence > request.sequence) {
            before = before->previous;
        }

        request.previous                                 = before;
        request.next                                     = before ? before->next : m_first;
        (request.next ? request.next->previous : m_last) = &request;
        (before ? before->next : m_first)                = &request;
    }

    void RequestList::remove(RequestState& request) noexcept {
        (request.previous ? request.previous->next : m_first) = request.next;
        (request.next ? request.next->previous : m_last)      = request.previous;
        request.previous                                      = nullptr;
        request.next                                          = nullptr;
    }

    IoScheduler::~IoScheduler() {
        {
            const std::lock_guard lock(m_mutex);
            m_is_accepting = false;
            static_cast<void>(WG_ENSURE(
                !m_requests || m_requests->empty(),
                "Drain completion queues before shutting down asynchronous IO"
            ));
            if (m_requests) {
                m_requests->for_each([&](IoRequestHandle, RequestState& request) { cancel_waiting(request); });
            }

            m_is_stopping = true;
        }

        m_wake.notify_all();
        for (u32 i = 0; i < m_constructed_threads; ++i) {
            if (m_threads[i].thread.is_joinable()) {
                m_threads[i].thread.join();
            }
        }

        std::destroy_n(m_threads, m_constructed_threads);
        m_allocator.deallocate(m_threads);
    }

    Status IoScheduler::initialize(const AsyncIoDesc& desc) noexcept {
        if (desc.thread_count < MIN_THREADS || desc.thread_count > MAX_THREADS || desc.max_requests == 0) {
            return StatusCode::InvalidArgument;
        }

        constexpr usize SLOT_SIZE = sizeof(RequestState) + sizeof(wmoge::detail::SlotInfo);
        constexpr usize PER_PAGE  = (REQUEST_PAGE_SIZE - alignof(RequestState)) / SLOT_SIZE;
        const usize     pages     = (desc.max_requests - 1) / PER_PAGE + 1;
        WG_TRY(m_pages.initialize({
            .page_size     = REQUEST_PAGE_SIZE,
            .initial_pages = pages,
            .max_pages     = pages,
            .domain        = m_allocator.get_domain(),
        }));
        m_requests.emplace(m_pages, m_allocator);
        WG_TRY(m_requests->try_reserve(desc.max_requests, WG_ALLOC_META("io request pool")));
        WG_TRY(m_last_writes.try_reserve(desc.max_requests, WG_ALLOC_META("io write order")));
        m_max_requests = desc.max_requests;
        m_byte_rate    = desc.byte_rate;
        m_budget_time  = platform::Clock::now();
        refill_budget();
        reset_stats();

        m_threads = try_allocate_storage<IoThread>(m_allocator, desc.thread_count, WG_ALLOC_META("io threads"));
        if (!m_threads) {
            return StatusCode::OutOfMemory;
        }

        m_thread_count = desc.thread_count;
        for (u32 i = 0; i < m_thread_count; ++i) {
            IoThread& thread = *std::construct_at(m_threads + i);
            thread.scheduler = this;
            ++m_constructed_threads;
            if (!thread.waiter.is_valid()) {
                return StatusCode::SystemError;
            }

            const auto name = format<platform::Thread::MAX_NAME_SIZE>("io thread {}", i + 1);
            WG_TRY(thread.thread.start({
                .name       = name,
                .stack_size = THREAD_STACK_SIZE,
                .function   = &run_thread,
                .context    = &thread,
            }));
        }

        const std::lock_guard lock(m_mutex);
        m_is_accepting = true;
        return StatusCode::Ok;
    }

    template<typename Desc>
    Status IoScheduler::submit(Span<const Desc> descs, Span<IoRequestHandle> out_handles) noexcept {
        WG_VERIFY(out_handles.empty() || out_handles.size() == descs.size());
        if (descs.empty()) {
            return StatusCode::Ok;
        }

        CompletionQueue* const queue = descs.front().queue;
        for (const Desc& desc : descs) {
            if (!queue || desc.queue != queue || static_cast<usize>(desc.priority) >= PRIORITY_COUNT) {
                return StatusCode::InvalidArgument;
            }
        }

        {
            const std::lock_guard lock(m_mutex);
            if (!m_is_accepting) {
                return StatusCode::Cancelled;
            }

            if (descs.size() > m_max_requests - m_requests->size()) {
                return StatusCode::OutOfCapacity;
            }

            // The list keeps a rejected batch apart from the queues, so it can be undone.
            RequestList accepted;
            Status      status;
            for (usize i = 0; i < descs.size() && status.is_ok(); ++i) {
                const IoRequestHandle handle  = m_requests->emplace();
                RequestState&         request = m_requests->get(handle);
                request.handle                = handle;
                request.queue                 = queue;
                request.user_data             = descs[i].user_data;
                request.priority              = descs[i].priority;
                request.sequence              = m_next_sequence++;
                status                        = prepare(descs[i], request);
                accepted.insert(request);
            }

            if (status.is_ok() && !queue->try_reserve(descs.size())) {
                status = StatusCode::OutOfCapacity;
            }

            if (!status) {
                while (RequestState* const request = accepted.front()) {
                    accepted.remove(*request);
                    release_resources(*request);
                    m_requests->destroy(request->handle);
                }

                return status;
            }

#if WG_ENABLE_STATS
            const platform::TimePoint now = platform::Clock::now();
#endif
            for (usize i = 0; RequestState* const request = accepted.front(); ++i) {
                accepted.remove(*request);
                if (!out_handles.empty()) {
                    out_handles[i] = request->handle;
                }

#if WG_ENABLE_STATS
                request->submit_time = now;
                ++m_stats.priorities[static_cast<usize>(request->priority)].queue_depth;
#endif
                if (request->operation == Operation::Write) {
                    start_write_order(*request);
                } else {
                    enqueue(*request);
                }
            }
        }

        // A thread that takes work wakes the next one while more is left.
        m_wake.notify_one();
        return StatusCode::Ok;
    }

    template Status IoScheduler::submit(Span<const ReadDesc>, Span<IoRequestHandle>) noexcept;
    template Status IoScheduler::submit(Span<const OpenDesc>, Span<IoRequestHandle>) noexcept;
    template Status IoScheduler::submit(Span<const WriteFileDesc>, Span<IoRequestHandle>) noexcept;

    void IoScheduler::cancel(IoRequestHandle handle) noexcept {
        {
            const std::lock_guard lock(m_mutex);
            RequestState* const   request = m_requests->find(handle);
            if (!request) {
                return;
            }

            cancel_waiting(*request);
        }

        m_wake.notify_one();
    }

    void IoScheduler::cancel_all(const CompletionQueue* queue) noexcept {
        {
            const std::lock_guard lock(m_mutex);
            m_requests->for_each([&](IoRequestHandle, RequestState& request) {
                if (request.queue == queue) {
                    cancel_waiting(request);
                }
            });
        }

        m_wake.notify_one();
    }

    void IoScheduler::set_priority(IoRequestHandle handle, Priority priority) noexcept {
        WG_VERIFY(static_cast<usize>(priority) < PRIORITY_COUNT);
        {
            const std::lock_guard lock(m_mutex);
            RequestState* const   request = m_requests->find(handle);
            if (!request || request->priority == priority) {
                return;
            }

#if WG_ENABLE_STATS
            --m_stats.priorities[static_cast<usize>(request->priority)].queue_depth;
            ++m_stats.priorities[static_cast<usize>(priority)].queue_depth;
#endif
            const bool was_queued = request->is_queued;
            if (was_queued) {
                dequeue(*request);
            }

            request->priority = priority;
            if (was_queued) {
                enqueue(*request);
            }
        }

        m_wake.notify_one();
    }

    AsyncIoStats IoScheduler::get_stats() const noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard    lock(m_mutex);
        AsyncIoStats             stats   = m_stats;
        const platform::Duration elapsed = platform::Clock::now() - m_stats_start;
        if (elapsed.count() > 0 && m_thread_count != 0) {
            stats.thread_utilization =
                platform::to_seconds(m_busy_time) / (platform::to_seconds(elapsed) * m_thread_count);
        }

        return stats;
#else
        return {};
#endif
    }

    void IoScheduler::reset_stats() noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        const AsyncIoStats    previous = m_stats;
        m_stats                        = {};
        for (usize i = 0; i < PRIORITY_COUNT; ++i) {
            m_stats.priorities[i].queue_depth = previous.priorities[i].queue_depth;
        }

        m_busy_time   = {};
        m_stats_start = platform::Clock::now();
#endif
    }

    Status IoScheduler::prepare(const ReadDesc& desc, RequestState& request) noexcept {
        request.operation   = Operation::Read;
        request.offset      = desc.offset;
        request.destination = desc.destination.data();
        request.size        = desc.destination.size();
        request.file        = m_files.acquire_file(desc.file);
        return request.file ? StatusCode::Ok : StatusCode::InvalidArgument;
    }

    Status IoScheduler::prepare(const OpenDesc& desc, RequestState& request) noexcept {
        request.operation = Operation::Open;
        return prepare_path(desc.path, PathUse::Read, request);
    }

    Status IoScheduler::prepare(const WriteFileDesc& desc, RequestState& request) noexcept {
        request.operation  = Operation::Write;
        request.data       = desc.data.data();
        request.size       = desc.data.size();
        request.durability = desc.durability;
        WG_TRY(prepare_path(desc.path, PathUse::WriteMember, request));
        request.path_key = get_path_key(request.location);
        return StatusCode::Ok;
    }

    Status IoScheduler::prepare_path(StringView path, PathUse use, RequestState& request) noexcept {
        if (!request.path.try_assign(path)) {
            return report("submit", path, {.status = StatusCode::OutOfCapacity});
        }

        return m_files.acquire(request.path, use, request.location);
    }

    void IoScheduler::release_resources(RequestState& request) noexcept {
        if (request.file) {
            m_files.release_file(*request.file);
        }

        if (request.location.root) {
            m_files.release(request.location);
        }
    }

    void IoScheduler::enqueue(RequestState& request) noexcept {
        Level& level      = get_level(request.priority);
        request.is_queued = true;
        (request.operation == Operation::Write ? level.writes : level.reads).insert(request);
    }

    void IoScheduler::dequeue(RequestState& request) noexcept {
        Level& level      = get_level(request.priority);
        request.is_queued = false;
        (request.operation == Operation::Write ? level.writes : level.reads).remove(request);
        if (level.reads.empty() && level.writes.empty()) {
            level.passed_over = 0;
        }
    }

    void IoScheduler::start_write_order(RequestState& request) noexcept {
        if (RequestState** const last = m_last_writes.find(request.path_key)) {
            request.path_previous = *last;
            (*last)->path_next    = &request;
            *last                 = &request;
            return;
        }

        m_last_writes.insert(request.path_key, &request);
        enqueue(request);
    }

    void IoScheduler::finish_write_order(RequestState& request) noexcept {
        RequestState* const previous = request.path_previous;
        RequestState* const next     = request.path_next;
        if (next) {
            next->path_previous = previous;
        } else if (previous) {
            *m_last_writes.find(request.path_key) = previous;
        } else {
            m_last_writes.remove(request.path_key);
        }

        if (previous) {
            previous->path_next = next;
        } else if (next) {
            enqueue(*next);
        }

        request.path_previous = nullptr;
        request.path_next     = nullptr;
    }

    void IoScheduler::cancel_waiting(RequestState& request) noexcept {
        const bool is_blocked = request.path_previous != nullptr;
        if (!request.is_queued && !is_blocked) {
            return;
        }

        if (request.is_queued) {
            dequeue(request);
        }

        if (request.operation == Operation::Write) {
            finish_write_order(request);
        }

        if (request.status.is_ok()) {
            request.status = StatusCode::Cancelled;
        }

        // Otherwise the last active thread completes the request.
        if (request.active == 0) {
            m_cancelled.insert(request);
        }
    }

    void IoScheduler::run_thread(void* context) noexcept {
        IoThread& thread = *static_cast<IoThread*>(context);
        thread.scheduler->run(thread);
    }

    void IoScheduler::run(IoThread& thread) noexcept {
        std::unique_lock lock(m_mutex);
        for (;;) {
            if (RequestState* const request = m_cancelled.front()) {
                m_cancelled.remove(*request);
                complete(*request, lock);
                continue;
            }

            Claim claim;
            if (try_claim(claim)) {
                if (m_sleeping != 0 && (has_work() || is_waiting_for_budget())) {
                    m_wake.notify_one();
                }

                execute(claim, thread.waiter, lock);
                continue;
            }

            if (m_is_stopping) {
                return;
            }

            ++m_sleeping;
            if (is_waiting_for_budget()) {
                m_wake.wait_for(lock, get_budget_delay());
            } else {
                m_wake.wait(lock);
            }
            --m_sleeping;
        }
    }

    void IoScheduler::execute(
        const Claim&                  claim,
        const native::ReadWaiter&     waiter,
        std::unique_lock<std::mutex>& lock
    ) noexcept {
        RequestState& request = *claim.request;
        lock.unlock();

        Status          status;
        FileHandle      opened_file;
        native::Outcome read_outcome;
        switch (request.operation) {
            case Operation::Read: {
                WG_PROFILE_SCOPE("read chunk");
                const Span<byte> destination(request.destination + claim.offset, claim.size);
                read_outcome =
                    native::read_file(request.file->native, request.offset + claim.offset, destination, waiter);
                status = read_outcome.status;
                break;
            }
            case Operation::Open: {
                WG_PROFILE_SCOPE("open file");
                const Result<FileHandle> file = m_files.open(request.location);
                status                        = file.status();
                if (file) {
                    opened_file = file.value();
                }
                break;
            }
            case Operation::Write: {
                WG_PROFILE_SCOPE("replace file");
                const Span<const byte> data(request.data, static_cast<usize>(request.size));
                status = m_files.write_file(request.location, data, request.durability);
                break;
            }
        }

        const u64 opened_size = opened_file ? m_files.get_size(opened_file) : 0;

        lock.lock();
#if WG_ENABLE_STATS
        m_busy_time += platform::Clock::now() - claim.start;
        if (status.is_ok() && request.operation != Operation::Open) {
            (request.operation == Operation::Read ? m_stats.bytes_read : m_stats.bytes_written) += claim.size;
        }
#endif
        m_active_low -= claim.priority == Priority::Low ? 1 : 0;
        if (request.operation == Operation::Write) {
            --m_active_writes;
            finish_write_order(request);
        }

        request.opened_file = opened_file;
        request.byte_count += request.operation == Operation::Open ? opened_size : claim.size;
        const bool is_first_failure = status.is_error() && request.status.is_ok();
        if (is_first_failure) {
            request.status = status;
            if (request.is_queued) {
                dequeue(request);
            }

            if (request.operation == Operation::Read) {
                static_cast<void>(report("read", request.file->path, read_outcome));
            }
        }

        if (--request.active == 0 && !request.is_queued) {
            complete(request, lock);
        }
    }

    void IoScheduler::complete(RequestState& request, std::unique_lock<std::mutex>& lock) noexcept {
        CompletionQueue* const queue = request.queue;
        const Completion       completion{
            .request    = request.handle,
            .status     = request.status,
            .byte_count = request.status.is_ok() ? request.byte_count : 0,
            .user_data  = request.user_data,
            .file       = request.opened_file,
        };

#if WG_ENABLE_STATS
        PriorityStats&           stats   = m_stats.priorities[static_cast<usize>(request.priority)];
        const platform::Duration latency = platform::Clock::now() - request.submit_time;
        ++stats.request_count;
        --stats.queue_depth;
        stats.latency += latency;
        stats.max_latency = std::max(stats.max_latency, latency);
        WG_PROFILE_VALUE("io queue depth", m_requests->size() - 1);
        WG_PROFILE_VALUE("io bytes read", m_stats.bytes_read);
#endif

        release_resources(request);
        m_requests->destroy(request.handle);

        lock.unlock();
        queue->publish(completion);
        lock.lock();
    }

    RequestState* IoScheduler::find_work(const Level& level, Priority priority) const noexcept {
        if (priority != Priority::High && is_rate_exceeded()) {
            return nullptr;
        }

        if (priority == Priority::Low && m_active_low >= m_thread_count / 2) {
            return nullptr;
        }

        RequestState* const read  = level.reads.front();
        RequestState* const write = m_active_writes < m_thread_count - 1 ? level.writes.front() : nullptr;
        if (!read || !write) {
            return read ? read : write;
        }

        return read->sequence < write->sequence ? read : write;
    }

    bool IoScheduler::try_select(RequestState*& out_request) noexcept {
        std::array<RequestState*, PRIORITY_COUNT> candidates{};
        usize                                     selected = PRIORITY_COUNT;
        for (usize i = 0; i < PRIORITY_COUNT; ++i) {
            candidates[i] = find_work(m_levels[i], static_cast<Priority>(i));
            if (candidates[i] && (selected == PRIORITY_COUNT || m_levels[i].passed_over >= STARVATION_LIMIT)) {
                selected = i;
            }
        }

        if (selected == PRIORITY_COUNT) {
            return false;
        }

        m_levels[selected].passed_over = 0;
        for (usize i = selected + 1; i < PRIORITY_COUNT; ++i) {
            m_levels[i].passed_over += candidates[i] ? 1 : 0;
        }

        out_request = candidates[selected];
        return true;
    }

    bool IoScheduler::try_claim(Claim& out_claim) noexcept {
        refill_budget();
        RequestState* selected = nullptr;
        if (!try_select(selected)) {
            return false;
        }

        RequestState& request = *selected;
        out_claim             = {
            .request  = &request,
            .priority = request.priority,
            .offset   = request.claimed,
            .size     = static_cast<usize>(request.size - request.claimed),
        };
        if (request.operation == Operation::Read) {
            out_claim.size = std::min(out_claim.size, READ_CHUNK_SIZE);
        }

        request.claimed += out_claim.size;
        ++request.active;
        if (request.claimed == request.size) {
            dequeue(request);
        }

        m_active_low += request.priority == Priority::Low ? 1 : 0;
        m_active_writes += request.operation == Operation::Write ? 1 : 0;
        charge_budget(request.priority, out_claim.size);
#if WG_ENABLE_STATS
        out_claim.start = platform::Clock::now();
#endif
        return true;
    }

    bool IoScheduler::has_work() const noexcept {
        if (!m_cancelled.empty()) {
            return true;
        }

        for (usize i = 0; i < PRIORITY_COUNT; ++i) {
            if (find_work(m_levels[i], static_cast<Priority>(i))) {
                return true;
            }
        }

        return false;
    }

    bool IoScheduler::is_waiting_for_budget() const noexcept {
        return is_rate_exceeded() && std::ranges::any_of(m_levels, [](const Level& level) {
                   return !level.reads.empty() || !level.writes.empty();
               });
    }

    void IoScheduler::refill_budget() noexcept {
        if (m_byte_rate == 0) {
            return;
        }

        const platform::TimePoint now     = platform::Clock::now();
        const f64                 rate    = static_cast<f64>(m_byte_rate);
        const f64                 elapsed = platform::to_seconds(now - m_budget_time);
        m_byte_budget                     = std::min(m_byte_budget + rate * elapsed, rate * MAX_BUDGET_TIME);
        m_budget_time                     = now;
    }

    void IoScheduler::charge_budget(Priority priority, u64 size) noexcept {
        if (m_byte_rate == 0) {
            return;
        }

        f64 budget = m_byte_budget - static_cast<f64>(size);
        if (priority == Priority::High) {
            // Urgent work delays the rest, but must not block it for long after a burst.
            budget = std::max(budget, std::min(m_byte_budget, -static_cast<f64>(m_byte_rate) * MAX_BUDGET_TIME));
        }

        m_byte_budget = budget;
    }

    platform::Duration IoScheduler::get_budget_delay() const noexcept {
        constexpr platform::Duration MIN_DELAY = std::chrono::milliseconds(1);
        constexpr platform::Duration MAX_DELAY = std::chrono::seconds(1);

        const f64  seconds = std::min(-m_byte_budget / static_cast<f64>(m_byte_rate), 1.0);
        const auto delay   = std::chrono::duration_cast<platform::Duration>(std::chrono::duration<f64>(seconds));
        return std::clamp(delay, MIN_DELAY, MAX_DELAY);
    }

} // namespace wmoge::io::detail
