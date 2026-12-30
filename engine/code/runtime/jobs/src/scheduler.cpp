// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "scheduler_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/system_info.hpp>

#include <algorithm>
#include <memory>
#include <utility>

namespace wmoge::jobs::detail {

    namespace {

        constexpr u32   MAX_WORKERS       = 256;
        constexpr usize WORKER_STACK_SIZE = 512 * 1'024;
        constexpr usize TASK_PAGE_SIZE    = 64 * 1'024;

        constinit thread_local JobContext* current_context = nullptr;

        /** @brief Install the context of a job for diagnostics and serial submission. */
        class ContextScope {
        public:
            explicit ContextScope(JobContext& context) noexcept
                : m_previous(std::exchange(current_context, &context)) {}
            ~ContextScope() { current_context = m_previous; }

            ContextScope(const ContextScope&)            = delete;
            ContextScope& operator=(const ContextScope&) = delete;

        private:
            JobContext* m_previous;
        };

        [[nodiscard]] constexpr u32 get_chunk_count(u32 item_count, u32 grain) noexcept {
            return item_count == 0 ? 0 : (item_count - 1) / grain + 1;
        }

        [[nodiscard]] constexpr ItemRange get_chunk_range(u32 item_count, u32 grain, u32 chunk) noexcept {
            const u32 begin = std::min(chunk * grain, item_count);
            return {.begin = begin, .end = begin + std::min(grain, item_count - begin)};
        }

        /** @brief Divide the logical cores minus one. Return InvalidArgument if one kind of work could never run. */
        Result<WorkerLayout> resolve_layout(const JobSystemDesc& desc) noexcept {
            const u32 core_count   = platform::get_system_info().logical_core_count;
            const u32 worker_count = std::max(core_count, 2u) - 1;

            WorkerLayout layout{.is_shared = desc.worker_mode == WorkerMode::Shared};
            layout.background_count = desc.background_worker_count.value_or(std::clamp(worker_count / 4, 1u, 4u));
            layout.frame_count      = desc.frame_worker_count.value_or(
                worker_count > layout.background_count ? worker_count - layout.background_count : 1
            );
            if (layout.frame_count > MAX_WORKERS || layout.background_count > MAX_WORKERS) {
                return StatusCode::InvalidArgument;
            }

            const bool is_serial = layout.frame_count + layout.background_count == 0;
            if (!layout.is_shared && !is_serial && (layout.frame_count == 0 || layout.background_count == 0)) {
                return StatusCode::InvalidArgument;
            }

            return layout;
        }

    } // namespace

    Scheduler::~Scheduler() {
        WG_VERIFY(!m_is_executing.load(), "A job graph is still running");
        {
            const std::lock_guard lock(m_task_mutex);
            m_is_accepting = false;
            static_cast<void>(
                WG_ENSURE(!m_tasks || m_tasks->empty(), "Drain background tasks before shutting down the job system")
            );
        }

        m_frame.stop();
        m_background.stop();
        for (u32 i = 0; i < m_constructed_slots; ++i) {
            if (m_workers[i].thread.is_joinable()) {
                m_workers[i].thread.join();
            }
        }

        std::destroy_n(m_workers, m_constructed_slots);
        m_allocator.deallocate(m_workers);
    }

    Status Scheduler::initialize(const JobSystemDesc& desc) noexcept {
        if (desc.max_tasks == 0 || desc.scratch_pages_per_worker == 0) {
            return StatusCode::InvalidArgument;
        }

        const Result<WorkerLayout> layout = resolve_layout(desc);
        if (!layout) {
            return layout.status();
        }

        m_layout            = layout.value();
        m_worker_count      = m_layout.frame_count + m_layout.background_count;
        m_main_thread       = platform::get_current_thread_id();
        m_allow_blocking_io = desc.allow_blocking_io;
        WG_TRY(create_task_pool(desc.max_tasks));
        WG_TRY(create_workers(desc));
        reset_stats();
        WG_TRY(start_threads());

        const std::lock_guard lock(m_task_mutex);
        m_is_accepting = true;
        return StatusCode::Ok;
    }

    void Scheduler::execute(JobGraphInstance& instance) noexcept {
        WG_PROFILE_SCOPE("execute job graph");
        WG_VERIFY(platform::get_current_thread_id() == m_main_thread, "Execute graphs on the main thread");
        WG_VERIFY(!m_is_executing.exchange(true), "A job graph is already running");

        m_main.start(0, false);
        begin_instance(instance, nullptr, 1);

        Worker& worker = m_workers[0];
        Claim   claim;
        while (m_main.wait_for_work(worker, claim)) {
            run_claim(worker, claim);
        }

        m_is_executing.store(false);

#if WG_ENABLE_PROFILING && WG_ENABLE_STATS
        const JobSystemStats stats = get_stats();
        WG_PROFILE_VALUE("frame worker utilization", stats.frame_utilization);
        WG_PROFILE_VALUE("background worker utilization", stats.background_utilization);
        WG_PROFILE_VALUE("background queue depth", stats.background.queue_depth);
#endif
    }

    Status Scheduler::submit(Span<const TaskDesc> tasks, Span<TaskHandle> out_handles) noexcept {
        WG_VERIFY(out_handles.empty() || out_handles.size() == tasks.size());
        if (tasks.empty()) {
            return StatusCode::Ok;
        }

        CompletionQueue* const queue = tasks.front().queue;
        for (const TaskDesc& task : tasks) {
            const bool is_priority_valid = static_cast<u32>(task.priority) < PRIORITY_COUNT;
            if (!task.function || !task.queue || task.queue != queue || !is_priority_valid
                || (task.count != 0 && task.grain == 0)) {
                return StatusCode::InvalidArgument;
            }
        }

        WorkList accepted;
        {
            const std::lock_guard lock(m_task_mutex);
            if (!m_is_accepting) {
                return StatusCode::Cancelled;
            }

            if (tasks.size() > m_max_tasks - m_tasks->size() || !queue->try_reserve(tasks.size())) {
                return StatusCode::OutOfCapacity;
            }

            for (usize i = 0; i < tasks.size(); ++i) {
                const TaskHandle handle = m_tasks->emplace(tasks[i]);
                TaskState&       task   = m_tasks->get(handle);
                task.handle             = handle;
                task.work.reset(get_level(WorkKind::Background, task.desc.priority));
                // A task without items still needs one turn to publish its completion.
                task.work.set_chunks(task.desc.count != 0 ? get_chunk_count(task.desc.count, task.desc.grain) : 1);
                accepted.push_back(task.work);
                if (!out_handles.empty()) {
                    out_handles[i] = handle;
                }
            }
        }

        if (!is_serial()) {
            WorkerGroup& group = get_background_group();
            while (Work* const work = accepted.front()) {
                accepted.remove(*work);
                group.push(*work);
            }
        } else if (current_context && current_context->m_worker.scheduler == this) {
            current_context->m_worker.deferred.append(accepted);
        } else {
            run_serial_tasks(accepted);
        }

        return StatusCode::Ok;
    }

    void Scheduler::cancel(TaskHandle handle) noexcept {
        const std::lock_guard lock(m_task_mutex);
        if (TaskState* const task = m_tasks->find(handle)) {
            task->is_cancelled.store(true);
        }
    }

    void Scheduler::signal(NodeState& node, u64 generation) noexcept {
        WG_VERIFY(node.generation.compare_exchange_strong(generation, generation + 1), "Stale completion token");
        if (--node.pending == 0) {
            complete_node(node);
        }
    }

    void Scheduler::run_nested(Worker& worker, const Claim& claim, bool is_owner) noexcept {
        {
            WG_PROFILE_SCOPE("nested job");
            NestedState&         state = *claim.work->nested;
            const ExecutionScope permissions(get_permissions(state.owner_work.level));
            JobContext           context(
                worker,
                state.owner_work,
                &state,
                worker.nested_scratch,
                {.begin = 0, .end = 1},
                0,
                worker.index
            );
            const ContextScope scope(context);
            claim.nested_job->function(context, claim.nested_job->data);
            worker.nested_scratch.reset();
        }

        worker.group->finish_nested(claim, is_owner);
    }

    JobSystemStats Scheduler::get_stats() const noexcept {
        JobSystemStats stats;
        for (const WorkKind kind : {WorkKind::Frame, WorkKind::Background}) {
            WorkStats& worker_stats = kind == WorkKind::Frame ? stats.frame : stats.background;
            m_main.add_stats(kind, stats.main_thread);
            m_frame.add_stats(kind, worker_stats);
            m_background.add_stats(kind, worker_stats);
        }

        stats.frame_utilization      = m_frame.get_utilization();
        stats.background_utilization = m_layout.is_shared ? stats.frame_utilization : m_background.get_utilization();
        return stats;
    }

    void Scheduler::reset_stats() noexcept {
        m_main.reset_stats();
        m_frame.reset_stats();
        m_background.reset_stats();
    }

    JobContext* Scheduler::get_current_context() noexcept {
        return current_context;
    }

    Status Scheduler::create_task_pool(u32 max_tasks) noexcept {
        constexpr usize SLOT_SIZE = sizeof(TaskState) + sizeof(wmoge::detail::SlotInfo);
        constexpr usize PER_PAGE  = (TASK_PAGE_SIZE - alignof(TaskState)) / SLOT_SIZE;
        const usize     pages     = (max_tasks - 1) / PER_PAGE + 1;
        WG_TRY(m_task_pages.initialize({
            .page_size     = TASK_PAGE_SIZE,
            .initial_pages = pages,
            .max_pages     = pages,
            .domain        = m_allocator.get_domain(),
        }));
        m_tasks.emplace(m_task_pages, m_allocator);
        WG_TRY(m_tasks->try_reserve(max_tasks, WG_ALLOC_META("job task pool")));
        m_max_tasks = max_tasks;
        return StatusCode::Ok;
    }

    Status Scheduler::create_workers(const JobSystemDesc& desc) noexcept {
        const u32   slots = get_worker_slot_count();
        const usize pages = static_cast<usize>(slots) * desc.scratch_pages_per_worker;
        WG_TRY(m_scratch_pages.initialize({
            .page_size     = desc.scratch_page_size,
            .initial_pages = pages,
            .max_pages     = pages,
            .domain        = m_allocator.get_domain(),
        }));

        m_workers = try_allocate_storage<Worker>(m_allocator, slots, WG_ALLOC_META("job workers"));
        if (!m_workers) {
            return StatusCode::OutOfMemory;
        }

        for (u32 i = 0; i < slots; ++i) {
            Worker& worker   = *std::construct_at(m_workers + i, m_scratch_pages);
            worker.scheduler = this;
            worker.index     = i;
            ++m_constructed_slots;
            if (i == 0) {
                worker.group = &m_main;
            } else {
                worker.group = i <= m_layout.frame_count || m_layout.is_shared ? &m_frame : &m_background;
            }
        }

        return StatusCode::Ok;
    }

    Status Scheduler::start_threads() noexcept {
        m_frame.start(m_layout.is_shared ? m_worker_count : m_layout.frame_count, true);
        m_background.start(m_layout.is_shared ? 0 : m_layout.background_count, true);
        for (u32 i = 1; i <= m_worker_count; ++i) {
            const bool       is_frame = i <= m_layout.frame_count;
            const StringView kind     = m_layout.is_shared ? "shared" : (is_frame ? "frame" : "background");
            const auto       name     = format<platform::Thread::MAX_NAME_SIZE>("{} worker {}", kind, i);
            WG_TRY(
                m_workers[i].thread.start({
                    .name       = name,
                    .stack_size = WORKER_STACK_SIZE,
                    .function   = &run_worker,
                    .context    = &m_workers[i],
                })
            );
        }

        return StatusCode::Ok;
    }

    void Scheduler::run_worker(void* context) noexcept {
        Worker& worker = *static_cast<Worker*>(context);
        Claim   claim;
        while (worker.group->wait_for_work(worker, claim)) {
            worker.scheduler->run_claim(worker, claim);
        }
    }

    WorkerGroup& Scheduler::get_group(JobType type) noexcept {
        return is_serial() || type == JobType::MainThread ? m_main : m_frame;
    }

    WorkerGroup& Scheduler::get_background_group() noexcept {
        return m_layout.is_shared ? m_frame : m_background;
    }

    ExecutionContext Scheduler::get_permissions(u32 level) const noexcept {
        const bool is_background = get_kind(level) == WorkKind::Background;
        return {
            .allow_heap_allocation = is_background,
            .allow_blocking_io     = is_background && m_allow_blocking_io,
        };
    }

    void Scheduler::run_claim(Worker& worker, const Claim& claim) noexcept {
        WorkerGroup& group = *worker.group;
        const u32    level = claim.work->level;
        if (claim.nested_job) {
            run_nested(worker, claim, false);
            static_cast<void>(group.should_yield(worker, level));
            return;
        }

        Work& work     = *claim.work;
        u32   chunk    = claim.chunk;
        u32   finished = 0;
        do {
            run_serial_tasks(run_chunk(worker, work, chunk));
            ++finished;
        } while (!group.should_yield(worker, level) && work.try_claim(chunk));

        if (group.leave(claim, finished)) {
            finish(work);
        }
    }

    WorkList Scheduler::run_chunk(Worker& worker, Work& work, u32 chunk) noexcept {
        NodeState* const node  = work.node;
        TaskState* const task  = work.task;
        ItemRange        range = {.begin = 0, .end = 1};
        if (node) {
            if (node->is_expanded) {
                range = get_chunk_range(node->item_count, node->definition.behavior.grain, chunk);
            }
        } else {
            if (task->desc.grain != 0) {
                range = get_chunk_range(task->desc.count, task->desc.grain, chunk);
            }

            if (range.size() == 0 || task->is_cancelled.load() || task->failure.load() != StatusCode::Ok) {
                work.skip_remaining_chunks();
                return {};
            }
        }

        std::unique_lock serial_lock(m_serial_mutex, std::defer_lock);
        if (is_serial()) {
            serial_lock.lock();
        }

        const ExecutionScope permissions(get_permissions(work.level));
        JobContext           context(worker, work, nullptr, worker.scratch, range, chunk, worker.index);
        const ContextScope   scope(context);
        if (node) {
            WG_PROFILE_SCOPE("frame job");
            run_node(*node, context);
        } else {
            WG_PROFILE_SCOPE("background task");
            task->desc.function(context, task->desc.data);
        }

        worker.scratch.reset();
        return std::exchange(worker.deferred, {});
    }

    void Scheduler::run_node(NodeState& node, JobContext& context) noexcept {
        const JobBehavior& behavior = node.definition.behavior;
        if (node.is_expanded) {
            behavior.function(context, node.data);
            return;
        }

        if (behavior.should_run && !behavior.should_run(node.data)) {
            node.is_skipped = true;
            return;
        }

        switch (behavior.type) {
            case JobType::Single:
            case JobType::MainThread:
                behavior.function(context, node.data);
                break;
            case JobType::Parallel:
                node.item_count = behavior.count(node.data);
                break;
            case JobType::Subgraph:
                node.runs = behavior.subgraph(node.data);
                break;
            case JobType::External:
                // Wait for the signal and for the start function, which may still run when the signal arrives.
                node.pending.store(2);
                behavior.external(context, CompletionToken(node, node.generation.load()), node.data);
                break;
        }
    }

    void Scheduler::run_serial_tasks(WorkList tasks) noexcept {
        while (Work* const work = tasks.front()) {
            tasks.remove(*work);
            const platform::TimePoint start = get_stats_time();
            u32                       chunk = 0;
            u32                       count = 0;
            while (work->try_claim(chunk)) {
                WorkList deferred = run_chunk(m_workers[0], *work, chunk);
                tasks.append(deferred);
                ++count;
            }

            m_main.record_serial(start, count);
            finish_task(*work->task);
        }
    }

    void Scheduler::finish(Work& work) noexcept {
        if (work.node) {
            finish_node(*work.node);
        } else {
            finish_task(*work.task);
        }
    }

    void Scheduler::finish_node(NodeState& node) noexcept {
        const JobBehavior& behavior = node.definition.behavior;
        if (!node.is_skipped && !node.is_expanded) {
            if (behavior.type == JobType::Parallel && node.item_count != 0) {
                node.is_expanded = true;
                node.work.set_chunks(get_chunk_count(node.item_count, behavior.grain));
                get_group(behavior.type).push_expanded(node.work);
                return;
            }

            if (behavior.type == JobType::Subgraph) {
                start_subgraphs(node);
                return;
            }

            if (behavior.type == JobType::External && --node.pending != 0) {
                return;
            }
        }

        complete_node(node);
    }

    void Scheduler::finish_task(TaskState& task) noexcept {
        Completion completion{.task = task.handle, .status = task.failure.load(), .user_data = task.desc.user_data};
        if (completion.status.is_ok() && task.is_cancelled.load()) {
            completion.status = StatusCode::Cancelled;
        }

        CompletionQueue& queue = *task.desc.queue;
        {
            const std::lock_guard lock(m_task_mutex);
            m_tasks->destroy(completion.task);
        }

        queue.publish(completion);
    }

    void Scheduler::begin_instance(JobGraphInstance& instance, NodeState* parent, u32 repeat_count) noexcept {
        WG_VERIFY(instance.m_is_initialized, "Initialize the graph instance before running it");
        WG_VERIFY(!instance.m_is_running.exchange(true), "A graph instance cannot run twice at the same time");
        instance.m_parent       = parent;
        instance.m_repeats_left = repeat_count;
        instance.m_scheduler    = this;
        start_instance(instance);
    }

    void Scheduler::start_instance(JobGraphInstance& instance) noexcept {
        do {
            const u32 count = instance.m_node_count;
            // The extra count keeps the instance alive until all of its first nodes are queued.
            instance.m_remaining.store(count + 1);
            for (u32 i = 0; i < count; ++i) {
                NodeState& node = instance.m_nodes[i];
                node.remaining_dependencies.store(node.definition.dependency_count);
            }

            for (u32 i = 0; i < count; ++i) {
                NodeState& node = instance.m_nodes[i];
                if (node.definition.dependency_count == 0) {
                    start_node(node);
                }
            }
        } while (--instance.m_remaining == 0 && advance_instance(instance));
    }

    bool Scheduler::advance_instance(JobGraphInstance& instance) noexcept {
        if (--instance.m_repeats_left != 0) {
            return true;
        }

        // The owner may reuse or destroy the instance as soon as its parent or the main thread continues.
        NodeState* const parent = std::exchange(instance.m_parent, nullptr);
        instance.m_is_running.store(false);
        if (!parent) {
            m_main.stop();
        } else if (--parent->pending == 0) {
            complete_node(*parent);
        }

        return false;
    }

    void Scheduler::start_subgraphs(NodeState& node) noexcept {
        node.pending.store(1);
        for (const SubgraphRun& run : node.runs) {
            if (run.repeat_count != 0) {
                WG_VERIFY(run.instance != nullptr);
                ++node.pending;
                begin_instance(*run.instance, &node, run.repeat_count);
            }
        }

        if (--node.pending == 0) {
            complete_node(node);
        }
    }

    void Scheduler::start_node(NodeState& node) noexcept {
        const JobBehavior& behavior = node.definition.behavior;
        node.is_skipped             = false;
        node.is_expanded            = false;
        node.work.reset(get_level(WorkKind::Frame, behavior.priority));
        get_group(behavior.type).push(node.work);
    }

    void Scheduler::complete_node(NodeState& node) noexcept {
        JobGraphInstance& instance = node.instance;
        const auto        successors =
            instance.m_successors.subspan(node.definition.first_successor, node.definition.successor_count);
        for (const u32 index : successors) {
            NodeState& successor = instance.m_nodes[index];
            if (--successor.remaining_dependencies == 0) {
                start_node(successor);
            }
        }

        if (--instance.m_remaining == 0 && advance_instance(instance)) {
            start_instance(instance);
        }
    }

} // namespace wmoge::jobs::detail
