// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/jobs/job_graph.hpp>

namespace wmoge::ecs {

    class World;

} // namespace wmoge::ecs

namespace wmoge::debug_draw {

    class DebugDraw;

} // namespace wmoge::debug_draw

namespace wmoge::jobs {

    class JobSystem;

} // namespace wmoge::jobs

namespace wmoge::runtime {

    namespace detail {

        /** @brief Data of the jobs that run one entry of a list. */
        struct WorldNode {
            wmoge::Optional<ecs::WorldRun>* run         = nullptr;
            u32                             index       = 0;
            u32                             batch_count = 0; ///< Found by the job before the batches.
        };

        /** @brief Data of the first and last job of a list. */
        struct WorldList {
            explicit WorldList(Allocator& allocator) noexcept
                : jobs(allocator) {}

            jobs::JobGraphInstance          jobs;
            ecs::World*                     world  = nullptr;
            debug_draw::DebugDraw*          shapes = nullptr;
            wmoge::Optional<ecs::WorldRun>* run    = nullptr;
            ecs::ListKind                   kind   = ecs::ListKind::Logic;
            ecs::Step                       step; ///< Of the next run.
        };

    } // namespace detail

    /**
     * @brief Job graphs for the lists of a world definition. Shared by all worlds with it.
     * The definition must outlive the graph, and the graph its instances.
     */
    class WorldGraph {
    public:
        explicit WorldGraph(Allocator& allocator) noexcept
            : m_allocator(allocator) {}

        WorldGraph(const WorldGraph&)            = delete;
        WorldGraph& operator=(const WorldGraph&) = delete;

        /** @brief Translate all lists. Call once during initialization. */
        WG_ENGINE_API Status initialize(const ecs::WorldDefinition& definition) noexcept;

    private:
        friend class WorldGraphInstance;

        Allocator&                      m_allocator;
        const ecs::WorldDefinition*     m_definition = nullptr;
        wmoge::Optional<jobs::JobGraph> m_graphs[ecs::detail::LIST_COUNT]; ///< Nothing for an empty list.
    };

    /** @brief Runs the systems of one world on the workers of the job system. */
    class WorldGraphInstance {
    public:
        explicit WorldGraphInstance(Allocator& allocator) noexcept
            : m_nodes(allocator),
              m_lists{detail::WorldList(allocator), detail::WorldList(allocator), detail::WorldList(allocator)} {}

        WorldGraphInstance(const WorldGraphInstance&)            = delete;
        WorldGraphInstance& operator=(const WorldGraphInstance&) = delete;

        /**
         * @brief Connect a world with the definition of the graph. Call once, when the world is created.
         * Before each run of a list, the shapes of its previous run are removed from the debug draw of the world.
         */
        WG_ENGINE_API Status
        initialize(const WorldGraph& graph, ecs::World& world, debug_draw::DebugDraw* shapes = nullptr) noexcept;

        /**
         * @brief Run a list and return once all its systems are complete. The result matches `ecs::run`.
         * Call it on the main thread, never from a job.
         */
        WG_ENGINE_API void run(jobs::JobSystem& jobs, ecs::ListKind list, const ecs::Step& step) noexcept;

        /**
         * @brief Prepare runs of a list for a subgraph job, which starts the returned instance.
         * Each run of the `tick` list uses the next tick number. Returns null for an empty list.
         */
        [[nodiscard]] WG_ENGINE_API jobs::JobGraphInstance*
        prepare(ecs::ListKind list, const ecs::Step& first_step) noexcept;

    private:
        ecs::World*                    m_world = nullptr;
        wmoge::Optional<ecs::WorldRun> m_run;   ///< Exists while a list runs.
        Array<detail::WorldNode>       m_nodes; ///< All lists in the order of ListKind.
        detail::WorldList              m_lists[ecs::detail::LIST_COUNT];
    };

} // namespace wmoge::runtime
