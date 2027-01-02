// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/job_graph.hpp>

#include "log_internal.hpp"
#include "scheduler_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace wmoge::jobs {

    namespace detail {

        namespace {

            constexpr u32 NOT_FOUND = (std::numeric_limits<u32>::max)();

        } // namespace

        /** @brief Collects all independent errors of one description before building its graph. */
        class GraphCompiler {
        public:
            GraphCompiler(JobRegistry& registry, const JobGraphDesc& desc) noexcept
                : m_registry(registry),
                  m_desc(desc),
                  m_jobs(registry.m_allocator),
                  m_ids(registry.m_allocator),
                  m_order(registry.m_allocator),
                  m_unresolved(registry.m_allocator),
                  m_visits(registry.m_allocator),
                  m_reachable(registry.m_allocator),
                  m_graph(registry.m_allocator) {}

            Result<JobGraph> compile() noexcept {
                m_registry.m_is_frozen = true;
                WG_TRY(reserve());
                resolve_jobs();
                check_dependencies();
                if (m_has_unique_jobs) {
                    WG_TRY(link_nodes());
                    sort_nodes();
                }
#if WG_ENABLE_VALIDATION
                if (!m_has_errors) {
                    WG_TRY(check_accesses());
                    log_unused_jobs();
                }
#endif
                if (m_has_errors) {
                    return StatusCode::InvalidArgument;
                }

                return std::move(m_graph);
            }

        private:
            Status reserve() noexcept {
                const usize count = m_desc.nodes.size();
                if (count >= NOT_FOUND) {
                    return StatusCode::OutOfCapacity;
                }

                WG_TRY(m_jobs.try_reserve(count, WG_ALLOC_META("job graph compilation")));
                WG_TRY(m_ids.try_reserve(count, WG_ALLOC_META("job graph compilation")));
                WG_TRY(m_order.try_reserve(count, WG_ALLOC_META("job graph compilation")));
                WG_TRY(m_unresolved.try_reserve(count, WG_ALLOC_META("job graph compilation")));
                WG_TRY(m_visits.try_reserve(count, WG_ALLOC_META("job graph compilation")));
                return m_graph.m_nodes.try_reserve(count, WG_ALLOC_META("job graph nodes"));
            }

            void resolve_jobs() noexcept {
                for (const JobNodeDesc& node : m_desc.nodes) {
                    const StringId   id  = StringId::from_string(node.name);
                    const JobRecord* job = m_registry.find(id);
                    if (!job) {
                        report_error();
                        WG_LOG_ERROR(LOG_JOBS, "Graph '{}': unknown job '{}'", m_desc.name, node.name);
                    }

                    if (find_node(id) != NOT_FOUND) {
                        report_error();
                        m_has_unique_jobs = false;
                        WG_LOG_ERROR(LOG_JOBS, "Graph '{}': job '{}' appears twice", m_desc.name, node.name);
                    }

                    JobBehavior behavior = job ? job->behavior : JobBehavior{.id = id};
                    apply_overrides(node, job != nullptr, behavior);
                    m_ids.push_back(id);
                    m_jobs.push_back(job);
                    m_graph.m_nodes.push_back({.behavior = behavior});
                }
            }

            void apply_overrides(const JobNodeDesc& node, bool is_known, JobBehavior& inout_behavior) noexcept {
                if (node.grain) {
                    if (*node.grain == 0 || (is_known && inout_behavior.type != JobType::Parallel)) {
                        report_error();
                        WG_LOG_ERROR(
                            LOG_JOBS,
                            "Graph '{}': job '{}' has an invalid grain. Only parallel jobs accept one above zero",
                            m_desc.name,
                            node.name
                        );
                    }

                    inout_behavior.grain = *node.grain;
                }

                if (node.priority) {
                    if (*node.priority > Priority::Low) {
                        report_error();
                        WG_LOG_ERROR(LOG_JOBS, "Graph '{}': job '{}' has an invalid priority", m_desc.name, node.name);
                    }

                    inout_behavior.priority = *node.priority;
                }
            }

            void check_dependencies() noexcept {
                for (const JobNodeDesc& node : m_desc.nodes) {
                    for (const StringView dependency : node.after) {
                        if (find_node(StringId::from_string(dependency)) == NOT_FOUND) {
                            report_error();
                            WG_LOG_ERROR(
                                LOG_JOBS,
                                "Graph '{}': job '{}' depends on '{}', which is not in the graph",
                                m_desc.name,
                                node.name,
                                dependency
                            );
                        }
                    }
                }
            }

            /** @brief Store edges from each job to its successors. Missing dependencies are already reported. */
            Status link_nodes() noexcept {
                Array<GraphNode>& nodes = m_graph.m_nodes;
                for_each_edge([&nodes](u32 from, u32 to) {
                    ++nodes[from].successor_count;
                    ++nodes[to].dependency_count;
                });

                usize edge_count = 0;
                for (GraphNode& node : nodes) {
                    node.first_successor = static_cast<u32>(edge_count);
                    edge_count += node.successor_count;
                    node.successor_count = 0;
                }

                if (edge_count >= NOT_FOUND) {
                    return StatusCode::OutOfCapacity;
                }

                WG_TRY(m_graph.m_successors.try_reserve(edge_count, WG_ALLOC_META("job graph edges")));
                m_graph.m_successors.resize(edge_count);
                for_each_edge([&nodes, this](u32 from, u32 to) {
                    GraphNode& node                                                     = nodes[from];
                    m_graph.m_successors[node.first_successor + node.successor_count++] = to;
                });
                return StatusCode::Ok;
            }

            void sort_nodes() noexcept {
                const u32 count = static_cast<u32>(m_graph.m_nodes.size());
                for (u32 i = 0; i < count; ++i) {
                    m_unresolved.push_back(m_graph.m_nodes[i].dependency_count);
                    if (m_unresolved[i] == 0) {
                        m_order.push_back(i);
                    }
                }

                for (usize i = 0; i < m_order.size(); ++i) {
                    for (const u32 successor : get_successors(m_order[i])) {
                        if (--m_unresolved[successor] == 0) {
                            m_order.push_back(successor);
                        }
                    }
                }

                if (m_order.size() != count) {
                    report_cycles();
                }
            }

            /** @brief Every unsorted job has an unsorted dependency, so following them always enters a cycle. */
            void report_cycles() noexcept {
                m_visits.resize(m_desc.nodes.size());
                for (u32 start = 0; start < m_unresolved.size(); ++start) {
                    if (m_unresolved[start] == 0) {
                        continue;
                    }

                    const u32 visit = start + 1;
                    u32       node  = start;
                    while (m_visits[node] == 0) {
                        m_visits[node] = visit;
                        node           = get_unsorted_dependency(node);
                    }

                    if (m_visits[node] == visit) {
                        report_cycle(node);
                    }
                }
            }

            void report_cycle(u32 first) noexcept {
                constexpr StringView ELLIPSIS = "...";
                FixedString<384>     chain{};
                u32                  node        = first;
                bool                 is_complete = chain.try_append(m_desc.nodes[first].name);
                do {
                    node        = get_unsorted_dependency(node);
                    is_complete = is_complete && chain.size() + ELLIPSIS.size() < chain.capacity()
                                  && chain.try_append(" after ") && chain.try_append(m_desc.nodes[node].name);
                } while (node != first);

                report_error();
                WG_LOG_ERROR(
                    LOG_JOBS,
                    "Graph '{}': dependency cycle: {}{}",
                    m_desc.name,
                    chain,
                    is_complete ? StringView{} : ELLIPSIS
                );
            }

#if WG_ENABLE_VALIDATION
            Status check_accesses() noexcept {
                const u32   count = static_cast<u32>(m_graph.m_nodes.size());
                const usize words = (static_cast<usize>(count) + 63) / 64;
                usize       total = 0;
                if (!try_multiply(words, static_cast<usize>(count), total)) {
                    return StatusCode::Overflow;
                }

                WG_TRY(m_reachable.try_reserve(total, WG_ALLOC_META("job graph compilation")));
                m_reachable.resize(total);
                // Row n holds every job that completes before job n.
                for (const u32 node : m_order) {
                    for (const u32 successor : get_successors(node)) {
                        for (usize i = 0; i < words; ++i) {
                            m_reachable[successor * words + i] |= m_reachable[node * words + i];
                        }
                        m_reachable[successor * words + node / 64] |= u64{1} << (node % 64);
                    }
                }

                const auto is_before = [this, words](u32 first, u32 second) {
                    return (m_reachable[second * words + first / 64] >> (first % 64) & 1) != 0;
                };
                for (u32 first = 0; first < count; ++first) {
                    for (u32 second = first + 1; second < count; ++second) {
                        if (!is_before(first, second) && !is_before(second, first)) {
                            check_conflicts(first, second);
                        }
                    }
                }

                return StatusCode::Ok;
            }

            void check_conflicts(u32 first, u32 second) noexcept {
                const Span<const StringId> first_writes  = get_writes(first);
                const Span<const StringId> second_writes = get_writes(second);
                for (const StringId resource : first_writes) {
                    if (contains(get_reads(second), resource) || contains(second_writes, resource)) {
                        report_conflict(first, second, resource);
                    }
                }

                for (const StringId resource : second_writes) {
                    if (contains(get_reads(first), resource) && !contains(first_writes, resource)) {
                        report_conflict(first, second, resource);
                    }
                }
            }

            void report_conflict(u32 first, u32 second, StringId resource) noexcept {
                report_error();
                WG_LOG_ERROR(
                    LOG_JOBS,
                    "Graph '{}': jobs '{}' and '{}' access resource {} without a dependency between them",
                    m_desc.name,
                    m_desc.nodes[first].name,
                    m_desc.nodes[second].name,
                    resource
                );
            }

            void log_unused_jobs() const noexcept {
                for (const JobRecord& job : m_registry.m_jobs) {
                    if (find_node(job.behavior.id) == NOT_FOUND) {
                        WG_LOG_INFO(
                            LOG_JOBS,
                            "Graph '{}' does not use registered job {}",
                            m_desc.name,
                            job.behavior.id
                        );
                    }
                }
            }

            [[nodiscard]] Span<const StringId> get_reads(u32 node) const noexcept {
                const JobRecord& job = *m_jobs[node];
                return m_registry.m_accesses.as_span().subspan(job.first_access, job.read_count);
            }

            [[nodiscard]] Span<const StringId> get_writes(u32 node) const noexcept {
                const JobRecord& job = *m_jobs[node];
                return m_registry.m_accesses.as_span().subspan(job.first_access + job.read_count, job.write_count);
            }

            [[nodiscard]] static bool contains(Span<const StringId> resources, StringId resource) noexcept {
                return std::ranges::find(resources, resource) != resources.end();
            }
#endif

            [[nodiscard]] u32 find_node(StringId id) const noexcept {
                for (u32 i = 0; i < m_ids.size(); ++i) {
                    if (m_ids[i] == id) {
                        return i;
                    }
                }

                return NOT_FOUND;
            }

            [[nodiscard]] Span<const u32> get_successors(u32 node) const noexcept {
                const GraphNode& graph_node = m_graph.m_nodes[node];
                return m_graph.m_successors.as_span().subspan(graph_node.first_successor, graph_node.successor_count);
            }

            [[nodiscard]] u32 get_unsorted_dependency(u32 node) const noexcept {
                for (const StringView name : m_desc.nodes[node].after) {
                    const u32 dependency = find_node(StringId::from_string(name));
                    if (dependency != NOT_FOUND && m_unresolved[dependency] != 0) {
                        return dependency;
                    }
                }

                WG_UNREACHABLE();
            }

            template<typename F>
            void for_each_edge(F&& visit) const {
                for (u32 to = 0; to < m_desc.nodes.size(); ++to) {
                    for (const StringView name : m_desc.nodes[to].after) {
                        const u32 from = find_node(StringId::from_string(name));
                        if (from != NOT_FOUND) {
                            visit(from, to);
                        }
                    }
                }
            }

            void report_error() noexcept { m_has_errors = true; }

        private:
            JobRegistry&            m_registry;
            const JobGraphDesc&     m_desc;
            Array<const JobRecord*> m_jobs; ///< Null for unknown jobs.
            Array<StringId>         m_ids;
            Array<u32>              m_order;      ///< Dependencies before dependents. Omits cycles.
            Array<u32>              m_unresolved; ///< Unsorted dependencies per job.
            Array<u32>              m_visits;
            Array<u64>              m_reachable;
            JobGraph                m_graph;
            bool                    m_has_errors      = false;
            bool                    m_has_unique_jobs = true;
        };

    } // namespace detail

    Result<JobGraph> compile(JobRegistry& registry, const JobGraphDesc& desc) noexcept {
        return detail::GraphCompiler(registry, desc).compile();
    }

    JobGraphInstance::~JobGraphInstance() {
        WG_VERIFY(!m_is_running.load(), "The graph instance is still running");
        std::destroy_n(m_nodes, m_node_count);
        m_allocator.deallocate(m_nodes);
    }

    Status JobGraphInstance::initialize(const JobGraph& graph) noexcept {
        WG_VERIFY(!m_is_initialized, "The graph instance is already initialized");
        const u32 count = static_cast<u32>(graph.m_nodes.size());
        if (count != 0) {
            m_nodes = try_allocate_storage<detail::NodeState>(m_allocator, count, WG_ALLOC_META("job graph instance"));
            if (!m_nodes) {
                return StatusCode::OutOfMemory;
            }
        }

        for (; m_node_count < count; ++m_node_count) {
            std::construct_at(m_nodes + m_node_count, *this, graph.m_nodes[m_node_count]);
        }

        m_successors     = graph.m_successors.as_span();
        m_is_initialized = true;
        return StatusCode::Ok;
    }

    bool JobGraphInstance::bind(StringId name, void* data) noexcept {
        WG_VERIFY(m_is_initialized && !m_is_running.load());
        detail::NodeState* const node = find(name);
        if (!node) {
            return false;
        }

        node->data = data;
        return true;
    }

    JobNodeStats JobGraphInstance::get_node_stats(StringId name) const noexcept {
        WG_VERIFY(!m_is_running.load());
        const detail::NodeState* const node = find(name);
        WG_VERIFY(node != nullptr);
#if WG_ENABLE_STATS
        return {.wait_time = node->work.wait_time, .run_time = node->work.run_time};
#else
        return {};
#endif
    }

    detail::NodeState* JobGraphInstance::find(StringId name) const noexcept {
        for (u32 i = 0; i < m_node_count; ++i) {
            if (m_nodes[i].definition.behavior.id == name) {
                return m_nodes + i;
            }
        }

        return nullptr;
    }

    void CompletionToken::signal() const noexcept {
        WG_VERIFY(m_node != nullptr);
        m_node->instance.m_scheduler->signal(*m_node, m_generation);
    }

} // namespace wmoge::jobs
