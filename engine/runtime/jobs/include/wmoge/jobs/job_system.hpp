// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/jobs/task.hpp>
#include <wmoge/platform/clock.hpp>

namespace wmoge::jobs {

    /** @brief How frame jobs and background tasks divide the workers. */
    enum class WorkerMode : u8 {
        Dedicated, ///< Separate groups with stable frame times, for games.
        Shared,    ///< One group that prefers frame jobs, for the editor and tools.
    };

    /** @brief Startup configuration. Setting both worker counts to zero selects serial mode. */
    struct JobSystemDesc {
        MemoryDomainId memory_domain = 0; ///< Charged for all storage of the system.
        WorkerMode     worker_mode   = WorkerMode::Dedicated;
        Optional<u32>  frame_worker_count;                    ///< Defaults to the remaining logical cores.
        Optional<u32>  background_worker_count;               ///< Defaults to a quarter of the workers, from 1 to 4.
        u32            max_tasks                = 4'096;      ///< Background tasks in flight.
        usize          scratch_page_size        = 64 * 1'024; ///< Upper bound of one scratch request.
        u32            scratch_pages_per_worker = 4;          ///< Also reserved for the main thread.
        bool           allow_blocking_io        = false;      ///< Let background tasks block on files, for tools.
    };

    /** @brief Activity of one kind of work since the last reset. */
    struct WorkStats {
        u64                job_count   = 0; ///< Started jobs or tasks.
        u64                chunk_count = 0;
        platform::Duration run_time{};          ///< Sum over all workers.
        platform::Duration wait_time{};         ///< Sum of the time from ready to start.
        platform::Duration max_wait_time{};     ///< Longest time from ready to start.
        u32                queue_depth     = 0; ///< Entries waiting now.
        u32                max_queue_depth = 0;
    };

    /** @brief Zero when statistics are disabled. In shared mode both utilizations describe the shared group. */
    struct JobSystemStats {
        WorkStats main_thread; ///< Main-thread nodes, or everything in serial mode.
        WorkStats frame;
        WorkStats background;
        f64       frame_utilization      = 0.0; ///< Busy fraction of the worker time.
        f64       background_utilization = 0.0;
    };

    /**
     * @brief Worker threads that run job graphs and background tasks. Nothing is allocated after initialization.
     *
     * @par Thread safety
     * Submit, cancel and read statistics from any thread. All other operations run on the main thread, which is the
     * thread that initialized the system.
     */
    class JobSystem {
    public:
        explicit JobSystem(MemoryDomainId memory_domain = 0) noexcept
            : m_allocator(memory_domain) {}
        ~JobSystem() { shutdown(); }

        JobSystem(const JobSystem&)            = delete;
        JobSystem& operator=(const JobSystem&) = delete;

        /** @brief Reserve all storage and start the workers. The memory domain is fixed by the constructor. */
        WG_ENGINE_API Status initialize(const JobSystemDesc& desc) noexcept;

        /** @brief Finish active tasks and join the workers. Consumers drain their tasks first. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Run every node and return once all have completed. Never call it from a job. */
        WG_ENGINE_API void execute(JobGraphInstance& instance) noexcept;

        /**
         * @brief Start a background task that produces exactly one completion.
         * Return OutOfCapacity without a free slot or queue space and Cancelled during shutdown.
         */
        WG_ENGINE_API Status submit(const TaskDesc& task, TaskHandle* out_handle = nullptr) noexcept;

        /**
         * @brief Submit all tasks or none. They must share one completion queue.
         * @param[out] out_handles Empty or as long as the batch.
         */
        WG_ENGINE_API Status submit(Span<const TaskDesc> tasks, Span<TaskHandle> out_handles = {}) noexcept;

        /** @brief Request cancellation. The completion still arrives. Stale handles are ignored. */
        WG_ENGINE_API void cancel(TaskHandle task) noexcept;

        /** @brief Size for arrays indexed by JobContext::get_worker_index. */
        [[nodiscard]] WG_ENGINE_API u32 get_worker_slot_count() const noexcept;

        [[nodiscard]] WG_ENGINE_API JobSystemStats get_stats() const noexcept;
        WG_ENGINE_API void reset_stats() noexcept;

    private:
        SystemAllocator    m_allocator;
        detail::Scheduler* m_scheduler = nullptr;
    };

} // namespace wmoge::jobs
