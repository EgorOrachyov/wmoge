// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/priority.hpp>

#include <initializer_list>

namespace wmoge::jobs {

    class JobGraph;
    class JobGraphInstance;
    class JobRegistry;
    struct JobGraphDesc;

    namespace detail {

        class GraphCompiler;
        struct NodeState;

    } // namespace detail

    /** @brief How a node of a job graph executes. */
    enum class JobType : u8 {
        Single,
        MainThread,
        Parallel,
        Subgraph,
        External,
    };

    /** @brief One instance started by a subgraph node. */
    struct SubgraphRun {
        JobGraphInstance* instance     = nullptr;
        u32               repeat_count = 1; ///< Runs in sequence. Zero skips the instance.
    };

    /** @brief Completes one run of an external node. The graph instance must outlive the signal. */
    class CompletionToken {
    public:
        CompletionToken() noexcept = default;

        /** @brief Call exactly once, from any thread. A stale or repeated signal is fatal in every build. */
        WG_ENGINE_API void signal() const noexcept;

    private:
        friend class detail::Scheduler;

        CompletionToken(detail::NodeState& node, u64 generation) noexcept
            : m_node(&node),
              m_generation(generation) {}

        detail::NodeState* m_node       = nullptr;
        u64                m_generation = 0;
    };

    // Callbacks receive the data bound to their node and follow the same rules as jobs.
    using JobConditionFunction = bool (*)(void* data);
    using JobCountFunction     = u32 (*)(void* data);
    using SubgraphFunction     = Span<const SubgraphRun> (*)(void* data);
    using ExternalFunction     = void (*)(JobContext& context, CompletionToken token, void* data);

    /** @brief Options shared by all node types except parallel ones. Lists are copied. */
    struct JobDesc {
        JobConditionFunction            should_run = nullptr;          ///< Evaluated when ready. Null always runs.
        Priority                        priority   = Priority::Normal; ///< A profile can override it.
        void*                           data       = nullptr;          ///< Used unless an instance binds other data.
        std::initializer_list<StringId> reads;
        std::initializer_list<StringId> writes;
    };

    /** @brief Options of a parallel node. Lists are copied. */
    struct ParallelJobDesc {
        JobCountFunction                count      = nullptr;          ///< Required. Evaluated when ready.
        u32                             grain      = 1;                ///< Items per chunk. A profile can override it.
        JobConditionFunction            should_run = nullptr;          ///< Evaluated when ready. Null always runs.
        Priority                        priority   = Priority::Normal; ///< A profile can override it.
        void*                           data       = nullptr;          ///< Used unless an instance binds other data.
        std::initializer_list<StringId> reads;
        std::initializer_list<StringId> writes;
    };

    /** @brief Fixed registration capacity. */
    struct JobRegistryDesc {
        u32 max_jobs     = 256;
        u32 max_accesses = 2'048; ///< Declared reads and writes of all jobs.
    };

    namespace detail {

        /** @brief What a job does, independent of its place in a graph. */
        struct JobBehavior {
            StringId             id;
            JobType              type       = JobType::Single;
            Priority             priority   = Priority::Normal;
            u32                  grain      = 1;
            JobConditionFunction should_run = nullptr;
            JobFunction          function   = nullptr;
            JobCountFunction     count      = nullptr;
            SubgraphFunction     subgraph   = nullptr;
            ExternalFunction     external   = nullptr;
            void*                data       = nullptr;
        };

        struct JobRecord {
            JobBehavior behavior;
            u32         first_access = 0; ///< Reads, followed by writes.
            u32         read_count   = 0;
            u32         write_count  = 0;
        };

    } // namespace detail

    /**
     * @brief Jobs that graphs can refer to by name. Compiling the first graph freezes it.
     *
     * Registration fails with InvalidArgument for duplicate names, missing functions, a zero grain or a frozen
     * registry and with OutOfCapacity when full. Use one thread at a time.
     */
    class JobRegistry {
    public:
        /** @brief The allocator also serves the graphs compiled from this registry and must outlive them. */
        explicit JobRegistry(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_jobs(allocator),
              m_accesses(allocator) {}

        JobRegistry(const JobRegistry&)            = delete;
        JobRegistry& operator=(const JobRegistry&) = delete;

        WG_ENGINE_API Status initialize(const JobRegistryDesc& desc = {}) noexcept;

        /** @brief Free the registrations. Compiled graphs stay valid. */
        void shutdown() noexcept {
            m_jobs.release();
            m_accesses.release();
        }

        WG_ENGINE_API Status add_single(StringId name, JobFunction function, const JobDesc& desc = {}) noexcept;
        WG_ENGINE_API Status add_main_thread(StringId name, JobFunction function, const JobDesc& desc = {}) noexcept;
        WG_ENGINE_API Status add_parallel(StringId name, JobFunction function, const ParallelJobDesc& desc) noexcept;

        /** @brief The returned list and its instances must stay valid until the node completes. */
        WG_ENGINE_API Status add_subgraph(StringId name, SubgraphFunction function, const JobDesc& desc = {}) noexcept;

        /** @brief The function starts work elsewhere and arranges for the token to be signaled. */
        WG_ENGINE_API Status add_external(StringId name, ExternalFunction function, const JobDesc& desc = {}) noexcept;

        [[nodiscard]] usize size() const noexcept { return m_jobs.size(); }
        [[nodiscard]] bool is_frozen() const noexcept { return m_is_frozen; }

    private:
        friend class detail::GraphCompiler;

        Status add_job(
            const detail::JobBehavior&      behavior,
            bool                            has_function,
            std::initializer_list<StringId> reads,
            std::initializer_list<StringId> writes
        ) noexcept;
        [[nodiscard]] const detail::JobRecord* find(StringId name) const noexcept;

    private:
        Allocator&               m_allocator;
        Array<detail::JobRecord> m_jobs;
        Array<StringId>          m_accesses;
        bool                     m_is_frozen = false;
    };

} // namespace wmoge::jobs
