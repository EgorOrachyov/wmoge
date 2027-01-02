// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/priority.hpp>
#include <wmoge/platform/clock.hpp>

#include <atomic>

namespace wmoge::jobs {

    /** @brief One job of a loaded profile. Views are borrowed during compilation. */
    struct JobNodeDesc {
        StringView             name;     ///< Registered job, at most once per graph.
        Span<const StringView> after;    ///< Jobs of this graph that complete first.
        Optional<u32>          grain;    ///< Replaces the registered grain of a parallel job.
        Optional<Priority>     priority; ///< Replaces the registered priority.
    };

    /** @brief Plain description of a graph, normally produced from a profile. */
    struct JobGraphDesc {
        StringView              name; ///< Profile name for diagnostics.
        Span<const JobNodeDesc> nodes;
    };

    namespace detail {

        struct GraphNode {
            JobBehavior behavior;
            u32         first_successor  = 0;
            u32         successor_count  = 0;
            u32         dependency_count = 0;
        };

    } // namespace detail

    /** @brief Frozen topology shared by any number of instances, which it must outlive. */
    class JobGraph {
    public:
        JobGraph(JobGraph&&) noexcept = default;

        [[nodiscard]] usize size() const noexcept { return m_nodes.size(); }

    private:
        friend class JobGraphInstance;
        friend class detail::GraphCompiler;

        explicit JobGraph(Allocator& allocator) noexcept
            : m_nodes(allocator),
              m_successors(allocator) {}

        Array<detail::GraphNode> m_nodes;
        Array<u32>               m_successors;
    };

    /**
     * @brief Validate a description, freeze the registry and build the graph. Use during initialization.
     *
     * Logs every error with the graph and job names, then returns InvalidArgument. Debug and Development also reject
     * unordered access conflicts and log registered jobs that the graph leaves out.
     */
    [[nodiscard]] WG_ENGINE_API Result<JobGraph> compile(JobRegistry& registry, const JobGraphDesc& desc) noexcept;

    /** @brief Timings of a node in the last run. Zero when statistics are disabled. */
    struct JobNodeStats {
        platform::Duration wait_time{}; ///< From ready to the start of the first chunk.
        platform::Duration run_time{};  ///< Sum over all workers.
    };

    /** @brief Counters and data of one run at a time. Destruction or changes while it runs are fatal. */
    class JobGraphInstance {
    public:
        explicit JobGraphInstance(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        WG_ENGINE_API ~JobGraphInstance();

        JobGraphInstance(const JobGraphInstance&)            = delete;
        JobGraphInstance& operator=(const JobGraphInstance&) = delete;

        /** @brief Allocate the state of every node. Call once. */
        WG_ENGINE_API Status initialize(const JobGraph& graph) noexcept;

        /** @brief Set the data passed to a job. Return false if the graph does not contain it. */
        WG_ENGINE_API bool bind(StringId name, void* data) noexcept;

        /** @brief Read between runs. The graph must contain the job. */
        [[nodiscard]] WG_ENGINE_API JobNodeStats get_node_stats(StringId name) const noexcept;

        [[nodiscard]] bool is_running() const noexcept { return m_is_running.load(); }

    private:
        friend class CompletionToken;
        friend class detail::Scheduler;

        [[nodiscard]] detail::NodeState* find(StringId name) const noexcept;

    private:
        Allocator&         m_allocator;
        detail::NodeState* m_nodes      = nullptr;
        u32                m_node_count = 0;
        Span<const u32>    m_successors;
        bool               m_is_initialized = false;
        std::atomic<bool>  m_is_running{false};
        std::atomic<u32>   m_remaining{0};           ///< Unfinished nodes, plus one while starting.
        u32                m_repeats_left = 0;       ///< Runs that have not completed.
        detail::NodeState* m_parent       = nullptr; ///< Subgraph node, null when executed directly.
        detail::Scheduler* m_scheduler    = nullptr;
    };

} // namespace wmoge::jobs
