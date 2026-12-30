// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "worker_group_internal.hpp"

#include <wmoge/core/containers/pool.hpp>
#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/task.hpp>

#include <atomic>
#include <mutex>

namespace wmoge::jobs::detail {

    /** @brief Run state of one graph node. */
    struct NodeState {
        NodeState(JobGraphInstance& owner, const GraphNode& graph_node) noexcept
            : instance(owner),
              definition(graph_node) {
            work.node = this;
        }

        JobGraphInstance&       instance;
        const GraphNode&        definition;
        void*                   data = nullptr;
        Work                    work;
        std::atomic<u32>        remaining_dependencies{0};
        std::atomic<u32>        pending{0};     ///< Unfinished subgraph instances or external completion steps.
        std::atomic<u64>        generation{1};  ///< Identifies the only valid completion token.
        u32                     item_count = 0; ///< Read by the preparation of a parallel node.
        Span<const SubgraphRun> runs;           ///< Read by the preparation of a subgraph node.
        bool                    is_skipped  = false;
        bool                    is_expanded = false; ///< Whether a parallel node runs its chunks.
    };

    /** @brief Pooled state of one background task. */
    struct TaskState {
        explicit TaskState(const TaskDesc& task) noexcept
            : desc(task) {
            work.task = this;
        }

        TaskDesc                desc;
        TaskHandle              handle;
        Work                    work;
        std::atomic<StatusCode> failure{StatusCode::Ok}; ///< First reported error.
        std::atomic<bool>       is_cancelled{false};
    };

    /** @brief Resolved worker counts. */
    struct WorkerLayout {
        u32  frame_count      = 0;
        u32  background_count = 0;
        bool is_shared        = false;
    };

    /** @brief Implementation of JobSystem. Owns the threads and all preallocated storage. */
    class Scheduler {
    public:
        explicit Scheduler(SystemAllocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~Scheduler();

        Scheduler(const Scheduler&)            = delete;
        Scheduler& operator=(const Scheduler&) = delete;

        /** @brief Leave a partial state for the destructor on failure. */
        Status initialize(const JobSystemDesc& desc) noexcept;

        void execute(JobGraphInstance& instance) noexcept;
        Status submit(Span<const TaskDesc> tasks, Span<TaskHandle> out_handles) noexcept;
        void cancel(TaskHandle handle) noexcept;
        void signal(NodeState& node, u64 generation) noexcept;

        /** @brief Run one job of a nested group on the calling worker. */
        void run_nested(Worker& worker, const Claim& claim, bool is_owner) noexcept;

        [[nodiscard]] bool is_serial() const noexcept { return m_worker_count == 0; }
        [[nodiscard]] u32 get_worker_slot_count() const noexcept { return m_worker_count + 1; }
        [[nodiscard]] JobSystemStats get_stats() const noexcept;
        void reset_stats() noexcept;

        /** @brief Context of the job running on this thread, null outside of jobs. */
        [[nodiscard]] static JobContext* get_current_context() noexcept;

    private:
        Status create_task_pool(u32 max_tasks) noexcept;
        Status create_workers(const JobSystemDesc& desc) noexcept;
        Status start_threads() noexcept;
        static void run_worker(void* context) noexcept;

        [[nodiscard]] WorkerGroup& get_group(JobType type) noexcept;
        [[nodiscard]] WorkerGroup& get_background_group() noexcept;
        [[nodiscard]] ExecutionContext get_permissions(u32 level) const noexcept;

        void run_claim(Worker& worker, const Claim& claim) noexcept;
        [[nodiscard]] WorkList run_chunk(Worker& worker, Work& work, u32 chunk) noexcept;
        void run_node(NodeState& node, JobContext& context) noexcept;
        void run_serial_tasks(WorkList tasks) noexcept;
        void finish(Work& work) noexcept;
        void finish_node(NodeState& node) noexcept;
        void finish_task(TaskState& task) noexcept;

        void begin_instance(JobGraphInstance& instance, NodeState* parent, u32 repeat_count) noexcept;
        void start_instance(JobGraphInstance& instance) noexcept;
        [[nodiscard]] bool advance_instance(JobGraphInstance& instance) noexcept;
        void start_subgraphs(NodeState& node) noexcept;
        void start_node(NodeState& node) noexcept;
        void complete_node(NodeState& node) noexcept;

    private:
        SystemAllocator&                m_allocator;
        PageAllocator                   m_scratch_pages;
        PageAllocator                   m_task_pages;
        WorkerGroup                     m_main;       ///< Main-thread nodes, or all nodes in serial mode.
        WorkerGroup                     m_frame;      ///< Also runs background tasks in shared mode.
        WorkerGroup                     m_background; ///< Unused in shared mode.
        WorkerLayout                    m_layout;
        Worker*                         m_workers           = nullptr; ///< Slot zero belongs to the main thread.
        u32                             m_worker_count      = 0;       ///< Threads, excluding the main thread.
        u32                             m_constructed_slots = 0;
        u64                             m_main_thread       = 0;
        bool                            m_allow_blocking_io = false;
        std::atomic<bool>               m_is_executing{false};
        std::mutex                      m_serial_mutex; ///< One job function at a time in serial mode.
        std::mutex                      m_task_mutex;   ///< Guards the task pool and admission.
        Optional<Pool<TaskState, Task>> m_tasks;        ///< Created once its pages exist.
        u32                             m_max_tasks    = 0;
        bool                            m_is_accepting = false;
    };

} // namespace wmoge::jobs::detail
