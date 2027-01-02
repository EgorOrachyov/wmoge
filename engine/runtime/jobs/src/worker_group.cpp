// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "worker_group_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>

#include <algorithm>
#include <chrono>

#if WG_ARCH_X64
    #include <immintrin.h>
#elif WG_COMPILER_MSVC
    #include <intrin.h>
#endif

namespace wmoge::jobs::detail {

    namespace {

        constexpr u32 SPIN_COUNT = 256;

        void pause() noexcept {
#if WG_ARCH_X64
            _mm_pause();
#elif WG_COMPILER_MSVC
            __yield();
#else
            __asm__ __volatile__("yield");
#endif
        }

    } // namespace

    void WorkList::push_back(Work& work) noexcept {
        work.previous                     = m_last;
        work.next                         = nullptr;
        (m_last ? m_last->next : m_first) = &work;
        m_last                            = &work;
    }

    void WorkList::push_front(Work& work) noexcept {
        work.previous                          = nullptr;
        work.next                              = m_first;
        (m_first ? m_first->previous : m_last) = &work;
        m_first                                = &work;
    }

    void WorkList::remove(Work& work) noexcept {
        (work.previous ? work.previous->next : m_first) = work.next;
        (work.next ? work.next->previous : m_last)      = work.previous;
        work.previous                                   = nullptr;
        work.next                                       = nullptr;
    }

    void WorkList::append(WorkList& other) noexcept {
        while (Work* const work = other.front()) {
            other.remove(*work);
            push_back(*work);
        }
    }

    void WorkerGroup::start(u32 worker_count, bool can_spin) noexcept {
        const std::lock_guard lock(m_mutex);
        m_worker_count = worker_count;
        m_can_spin     = can_spin;
        m_is_stopping  = false;
    }

    void WorkerGroup::stop() noexcept {
        // Notify under the lock, because the main thread may destroy a finished instance right after waking.
        const std::lock_guard lock(m_mutex);
        m_is_stopping = true;
        m_wake.notify_all();
    }

    void WorkerGroup::push(Work& work) noexcept {
        const std::lock_guard lock(m_mutex);
        link(work, false);
        wake(work.chunk_count);
    }

    void WorkerGroup::push_expanded(Work& work) noexcept {
        const std::lock_guard lock(m_mutex);
        link(work, true);
        wake(work.chunk_count);
    }

    bool WorkerGroup::wait_for_work(Worker& worker, Claim& out_claim) noexcept {
        std::unique_lock lock(m_mutex);
        while (!try_claim(worker, out_claim)) {
            if (m_is_stopping) {
                return false;
            }

            if (m_can_spin) {
                lock.unlock();
                spin();
                lock.lock();
            }

            ++m_sleeping;
            m_wake.wait(lock, [this] { return m_waiting_levels.load() != 0 || m_is_stopping; });
            --m_sleeping;
        }

        return true;
    }

    bool WorkerGroup::should_yield(Worker& worker, u32 level) const noexcept {
        const u32 waiting = m_waiting_levels.load();
        bool      result  = (waiting & ((1u << level) - 1)) != 0;
        for (u32 lower = level + 1; lower < LEVEL_COUNT; ++lower) {
            u32& passed_over = worker.passed_over[lower];
            passed_over      = (waiting & (1u << lower)) != 0 ? passed_over + 1 : 0;
            result           = result || passed_over >= STARVATION_LIMIT;
        }

        return result;
    }

    bool WorkerGroup::leave(const Claim& claim, u32 finished_chunks) noexcept {
        const std::lock_guard lock(m_mutex);
        Work&                 work = *claim.work;
#if WG_ENABLE_STATS
        const platform::Duration run_time = get_stats_time() - claim.start;
        WorkStats&               stats    = m_stats[static_cast<usize>(get_kind(work.level))];
        work.run_time += run_time;
        stats.run_time += run_time;
        stats.chunk_count += finished_chunks;
        m_busy_time += run_time;
#else
        static_cast<void>(finished_chunks);
#endif
        --work.users;
        if (!work.is_exhausted()) {
            return false;
        }

        if (work.is_linked) {
            unlink(work);
        }

        return work.users == 0;
    }

    bool WorkerGroup::add_nested(NestedState& state, JobFunction function, void* data, bool is_shared) noexcept {
        const std::lock_guard lock(m_mutex);
        NestedJob* const      job = state.first_free;
        if (!job) {
            return false;
        }

        state.first_free                                                      = job->next;
        *job                                                                  = {.function = function, .data = data};
        (state.last_waiting ? state.last_waiting->next : state.first_waiting) = job;
        state.last_waiting                                                    = job;
        if (is_shared) {
            if (!state.work.is_linked) {
                link(state.work, false);
            }
            wake(1);
        }

        state.owner_wake.notify_one();
        return true;
    }

    bool WorkerGroup::wait_for_nested(NestedState& state, Claim& out_claim) noexcept {
        std::unique_lock lock(m_mutex);
        state.owner_wake.wait(lock, [&state] { return state.first_waiting || state.running == 0; });
        if (!state.first_waiting) {
            return false;
        }

        claim_nested(state, out_claim);
        return true;
    }

    void WorkerGroup::finish_nested(const Claim& claim, bool is_owner) noexcept {
        const std::lock_guard lock(m_mutex);
        NestedState&          state = *claim.work->nested;
#if WG_ENABLE_STATS
        WorkStats& stats = m_stats[static_cast<usize>(get_kind(state.work.level))];
        ++stats.chunk_count;
        // The owner's own entry already covers the jobs that it runs while waiting.
        if (!is_owner) {
            const platform::Duration run_time = get_stats_time() - claim.start;
            stats.run_time += run_time;
            m_busy_time += run_time;
        }
#else
        static_cast<void>(is_owner);
#endif
        claim.nested_job->next = state.first_free;
        state.first_free       = claim.nested_job;
        if (--state.running == 0) {
            state.owner_wake.notify_one();
        }
    }

    bool WorkerGroup::is_nested_idle(const NestedState& state) noexcept {
        const std::lock_guard lock(m_mutex);
        return !state.first_waiting && state.running == 0;
    }

    void
    WorkerGroup::record_serial([[maybe_unused]] platform::TimePoint start, [[maybe_unused]] u32 chunk_count) noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        WorkStats&            stats = m_stats[static_cast<usize>(WorkKind::Background)];
        ++stats.job_count;
        stats.chunk_count += chunk_count;
        stats.run_time += get_stats_time() - start;
#endif
    }

    void
    WorkerGroup::add_stats([[maybe_unused]] WorkKind kind, [[maybe_unused]] WorkStats& inout_stats) const noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        const WorkStats&      stats = m_stats[static_cast<usize>(kind)];
        inout_stats.job_count += stats.job_count;
        inout_stats.chunk_count += stats.chunk_count;
        inout_stats.run_time += stats.run_time;
        inout_stats.wait_time += stats.wait_time;
        inout_stats.max_wait_time = std::max(inout_stats.max_wait_time, stats.max_wait_time);
        inout_stats.queue_depth += stats.queue_depth;
        inout_stats.max_queue_depth = std::max(inout_stats.max_queue_depth, stats.max_queue_depth);
#endif
    }

    f64 WorkerGroup::get_utilization() const noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        const f64 available = platform::to_seconds(get_stats_time() - m_stats_start) * static_cast<f64>(m_worker_count);
        return available > 0.0 ? std::min(platform::to_seconds(m_busy_time) / available, 1.0) : 0.0;
#else
        return 0.0;
#endif
    }

    void WorkerGroup::reset_stats() noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        for (WorkStats& stats : m_stats) {
            stats = {.queue_depth = stats.queue_depth, .max_queue_depth = stats.queue_depth};
        }

        m_busy_time   = {};
        m_stats_start = get_stats_time();
#endif
    }

    bool WorkerGroup::try_claim(Worker& worker, Claim& out_claim) noexcept {
        for (u32 level = 0; level < LEVEL_COUNT; ++level) {
            if (worker.passed_over[level] >= STARVATION_LIMIT) {
                worker.passed_over[level] = 0;
                if (try_claim_level(level, out_claim)) {
                    return true;
                }
            }
        }

        for (u32 level = 0; level < LEVEL_COUNT; ++level) {
            if (try_claim_level(level, out_claim)) {
                worker.passed_over[level] = 0;
                return true;
            }
        }

        return false;
    }

    bool WorkerGroup::try_claim_level(u32 level, Claim& out_claim) noexcept {
        while (Work* const work = m_queues[level].front()) {
            if (work->nested) {
                claim_nested(*work->nested, out_claim);
                return true;
            }

            u32 chunk = 0;
            if (!work->try_claim(chunk)) {
                unlink(*work);
                continue;
            }

            if (work->is_exhausted()) {
                unlink(*work);
            }

            ++work->users;
            out_claim = {.work = work, .chunk = chunk, .start = get_stats_time()};
#if WG_ENABLE_STATS
            if (!work->is_started) {
                WorkStats& stats = m_stats[static_cast<usize>(get_kind(level))];
                work->is_started = true;
                work->wait_time  = out_claim.start - work->ready_time;
                ++stats.job_count;
                stats.wait_time += work->wait_time;
                stats.max_wait_time = std::max(stats.max_wait_time, work->wait_time);
            }
#endif
            return true;
        }

        return false;
    }

    void WorkerGroup::claim_nested(NestedState& state, Claim& out_claim) noexcept {
        NestedJob* const job = state.first_waiting;
        state.first_waiting  = job->next;
        if (!state.first_waiting) {
            state.last_waiting = nullptr;
            if (state.work.is_linked) {
                unlink(state.work);
            }
        }

        ++state.running;
        out_claim = {.work = &state.work, .nested_job = job, .start = get_stats_time()};
    }

    void WorkerGroup::link(Work& work, bool is_front) noexcept {
        WorkList& queue = m_queues[work.level];
        if (is_front) {
            queue.push_front(work);
        } else {
            queue.push_back(work);
        }

        work.is_linked = true;
        m_waiting_levels.fetch_or(1u << work.level);
#if WG_ENABLE_STATS
        WorkStats& stats = m_stats[static_cast<usize>(get_kind(work.level))];
        ++stats.queue_depth;
        stats.max_queue_depth = std::max(stats.max_queue_depth, stats.queue_depth);
#endif
    }

    void WorkerGroup::unlink(Work& work) noexcept {
        WorkList& queue = m_queues[work.level];
        queue.remove(work);
        work.is_linked = false;
        if (queue.empty()) {
            m_waiting_levels.fetch_and(~(1u << work.level));
        }
#if WG_ENABLE_STATS
        --m_stats[static_cast<usize>(get_kind(work.level))].queue_depth;
#endif
    }

    void WorkerGroup::wake(u32 count) noexcept {
        if (count >= m_sleeping) {
            m_wake.notify_all();
            return;
        }

        for (u32 i = 0; i < count; ++i) {
            m_wake.notify_one();
        }
    }

    void WorkerGroup::spin() const noexcept {
        for (u32 i = 0; i < SPIN_COUNT && m_waiting_levels.load() == 0; ++i) {
            pause();
        }
    }

} // namespace wmoge::jobs::detail
