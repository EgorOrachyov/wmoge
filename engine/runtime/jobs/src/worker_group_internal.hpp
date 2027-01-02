// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/environment.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/priority.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/thread.hpp>

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace wmoge::jobs::detail {

    class WorkerGroup;
    struct TaskState;

    enum class WorkKind : u8 {
        Frame,
        Background,
    };

    /** @brief Queue levels in service order. All frame priorities precede all background priorities. */
    inline constexpr u32 PRIORITY_COUNT = 3;
    inline constexpr u32 LEVEL_COUNT    = 2 * PRIORITY_COUNT;

    /** @brief Consecutive chunks of higher priority before a worker takes one waiting chunk of a lower level. */
    inline constexpr u32 STARVATION_LIMIT = 64;

    [[nodiscard]] constexpr u32 get_level(WorkKind kind, Priority priority) noexcept {
        return static_cast<u32>(kind) * PRIORITY_COUNT + static_cast<u32>(priority);
    }

    [[nodiscard]] constexpr WorkKind get_kind(u32 level) noexcept {
        return level < PRIORITY_COUNT ? WorkKind::Frame : WorkKind::Background;
    }

    /** @brief Clock reads disappear together with statistics. */
    [[nodiscard]] inline platform::TimePoint get_stats_time() noexcept {
        if constexpr (WG_ENABLE_STATS) {
            return platform::Clock::now();
        } else {
            return {};
        }
    }

    /**
     * @brief One queue entry: a graph node, a background task or a nested group. Exactly one owner pointer is set.
     * The group mutex protects everything except the chunk counter.
     */
    struct Work {
        Work*            previous = nullptr;
        Work*            next     = nullptr;
        NodeState*       node     = nullptr;
        TaskState*       task     = nullptr;
        NestedState*     nested   = nullptr;
        std::atomic<u64> next_chunk{0}; ///< Exceeds the chunk count after late claims.
        u32              chunk_count = 1;
        u32              users       = 0; ///< Workers between claiming and leaving.
        u32              level       = 0;
        bool             is_linked   = false;
#if WG_ENABLE_STATS
        bool                is_started = false;
        platform::TimePoint ready_time{};
        platform::Duration  wait_time{};
        platform::Duration  run_time{};
#endif

        /** @brief Make the entry ready for a new execution. */
        void reset(u32 new_level) noexcept {
            level = new_level;
            set_chunks(1);
#if WG_ENABLE_STATS
            is_started = false;
            ready_time = get_stats_time();
            wait_time  = {};
            run_time   = {};
#endif
        }

        void set_chunks(u32 count) noexcept {
            chunk_count = count;
            next_chunk.store(0);
        }

        [[nodiscard]] bool try_claim(u32& out_chunk) noexcept {
            const u64 chunk = next_chunk.fetch_add(1);
            if (chunk >= chunk_count) {
                return false;
            }

            out_chunk = static_cast<u32>(chunk);
            return true;
        }

        void skip_remaining_chunks() noexcept { next_chunk.store(chunk_count); }
        [[nodiscard]] bool is_exhausted() const noexcept { return next_chunk.load() >= chunk_count; }
    };

    /** @brief Intrusive first in, first out list. */
    class WorkList {
    public:
        [[nodiscard]] Work* front() const noexcept { return m_first; }
        [[nodiscard]] bool empty() const noexcept { return !m_first; }

        void push_back(Work& work) noexcept;
        void push_front(Work& work) noexcept;
        void remove(Work& work) noexcept;

        /** @brief Move all entries of the other list to the end of this one. */
        void append(WorkList& other) noexcept;

    private:
        Work* m_first = nullptr;
        Work* m_last  = nullptr;
    };

    struct NestedJob {
        NestedJob*  next     = nullptr;
        JobFunction function = nullptr;
        void*       data     = nullptr;
    };

    /** @brief Shared state of a nested group, stored in the scratch of its owner. */
    struct NestedState {
        explicit NestedState(Work& owner) noexcept
            : owner_work(owner) {
            work.nested = this;
        }

        Work&                   owner_work;
        Work                    work;
        NestedJob*              first_free    = nullptr;
        NestedJob*              first_waiting = nullptr;
        NestedJob*              last_waiting  = nullptr;
        u32                     running       = 0;
        std::condition_variable owner_wake;
    };

    /** @brief Permission to run one chunk or one nested job. */
    struct Claim {
        Work*               work       = nullptr;
        NestedJob*          nested_job = nullptr;
        u32                 chunk      = 0;
        platform::TimePoint start{};
    };

    struct Worker {
        explicit Worker(PageAllocator& pages) noexcept
            : scratch(pages),
              nested_scratch(pages) {}

        Scheduler*                   scheduler = nullptr;
        WorkerGroup*                 group     = nullptr;
        u32                          index     = 0;
        std::array<u32, LEVEL_COUNT> passed_over{}; ///< Chunks of higher priority run while the level waited.
        ScratchAllocator             scratch;
        ScratchAllocator             nested_scratch;
        WorkList                     deferred; ///< Tasks submitted by the running job in serial mode.
        platform::Thread             thread;
    };

    /** @brief Priority queues served by one set of threads. The main thread uses a group of its own. */
    class WorkerGroup {
    public:
        /** @brief Accept work again after a stop. */
        void start(u32 worker_count, bool can_spin) noexcept;

        /** @brief Let waiting threads return once the queues are empty. */
        void stop() noexcept;

        void push(Work& work) noexcept;

        /** @brief Queue the chunks of a prepared node ahead of work that became ready later. */
        void push_expanded(Work& work) noexcept;

        /** @brief Sleep until there is work. Return false once the group is stopped and empty. */
        [[nodiscard]] bool wait_for_work(Worker& worker, Claim& out_claim) noexcept;

        /** @brief Account for a finished chunk and tell whether to look for other work before the next one. */
        [[nodiscard]] bool should_yield(Worker& worker, u32 level) const noexcept;

        /** @brief Return true to the last worker of an entry without remaining chunks. It then owns the entry. */
        [[nodiscard]] bool leave(const Claim& claim, u32 finished_chunks) noexcept;

        [[nodiscard]] bool add_nested(NestedState& state, JobFunction function, void* data, bool is_shared) noexcept;

        /** @brief Wait for a job of this group. Return false once none is waiting or running. */
        [[nodiscard]] bool wait_for_nested(NestedState& state, Claim& out_claim) noexcept;
        void finish_nested(const Claim& claim, bool is_owner) noexcept;
        [[nodiscard]] bool is_nested_idle(const NestedState& state) noexcept;

        /** @brief Account for a task that ran inside submit. */
        void record_serial(platform::TimePoint start, u32 chunk_count) noexcept;

        void add_stats(WorkKind kind, WorkStats& inout_stats) const noexcept;
        [[nodiscard]] f64 get_utilization() const noexcept;
        void reset_stats() noexcept;

    private:
        [[nodiscard]] bool try_claim(Worker& worker, Claim& out_claim) noexcept;
        [[nodiscard]] bool try_claim_level(u32 level, Claim& out_claim) noexcept;
        void claim_nested(NestedState& state, Claim& out_claim) noexcept;
        void link(Work& work, bool is_front) noexcept;
        void unlink(Work& work) noexcept;
        void wake(u32 count) noexcept;
        void spin() const noexcept;

    private:
        mutable std::mutex                m_mutex;
        std::condition_variable           m_wake;
        std::array<WorkList, LEVEL_COUNT> m_queues;
        std::atomic<u32>                  m_waiting_levels{0}; ///< One bit per queue with entries. Read as a hint.
        u32                               m_sleeping     = 0;
        u32                               m_worker_count = 0;
        bool                              m_can_spin     = false;
        bool                              m_is_stopping  = false;
#if WG_ENABLE_STATS
        std::array<WorkStats, 2> m_stats{}; ///< Indexed by kind.
        platform::Duration       m_busy_time{};
        platform::TimePoint      m_stats_start{};
#endif
    };

} // namespace wmoge::jobs::detail
