// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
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

    } // namespace detail

    /**
     * @brief Job graphs for the `tick` and `frame` list of a world definition. Shared by all worlds with it.
     * The definition must outlive the graph, and the graph its instances.
     */
    class WorldGraph {
    public:
        explicit WorldGraph(Allocator& allocator) noexcept
            : m_allocator(allocator) {}

        WorldGraph(const WorldGraph&)            = delete;
        WorldGraph& operator=(const WorldGraph&) = delete;

        /** @brief Translate both lists. Call once during initialization. */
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
              m_tick(allocator),
              m_frame(allocator) {}

        WorldGraphInstance(const WorldGraphInstance&)            = delete;
        WorldGraphInstance& operator=(const WorldGraphInstance&) = delete;

        /** @brief Connect a world with the definition of the graph. Call once, when the world is created. */
        WG_ENGINE_API Status initialize(const WorldGraph& graph, ecs::World& world) noexcept;

        /**
         * @brief Run a list and return once all its systems are complete. The result matches `ecs::run`.
         * Call it on the main thread, never from a job.
         */
        WG_ENGINE_API void run(jobs::JobSystem& jobs, ecs::ListKind list, const ecs::Step& step) noexcept;

    private:
        [[nodiscard]] jobs::JobGraphInstance& get_instance(ecs::ListKind list) noexcept {
            return list == ecs::ListKind::Tick ? m_tick : m_frame;
        }

    private:
        ecs::World*                    m_world = nullptr;
        wmoge::Optional<ecs::WorldRun> m_run;   ///< Exists while a list runs.
        Array<detail::WorldNode>       m_nodes; ///< The tick list, followed by the frame list.
        jobs::JobGraphInstance         m_tick;
        jobs::JobGraphInstance         m_frame;
    };

} // namespace wmoge::runtime
