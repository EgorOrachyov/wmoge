// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/context.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/ecs/world_definition.hpp>

namespace wmoge::ecs {

    /**
     * @brief One run of a list, for schedulers. Each entry waits for its dependencies.
     *
     * Call `prepare` once for a system, then `execute` once for each batch, in any order and on any thread. Call `sync`
     * for a synchronization point. The system is complete when its last batch returns. A world has one run at a time.
     */
    class WorldRun {
    public:
        WG_ENGINE_API WorldRun(World& world, ListKind list, const Step& step) noexcept;

        /** @brief Every system that was prepared must be complete. */
        WG_ENGINE_API ~WorldRun();

        WorldRun(const WorldRun&)            = delete;
        WorldRun& operator=(const WorldRun&) = delete;

        /** @brief Find the entities, group the messages and return the number of batches. Zero completes the system. */
        [[nodiscard]] WG_ENGINE_API u32 prepare(u32 node) noexcept;

        /** @brief Run one batch. The scratch memory is not reset. Systems read the worker index from Context. */
        WG_ENGINE_API void execute(u32 node, u32 batch, ScratchAllocator& scratch, u32 worker_index = 0) noexcept;

        /** @brief Apply all recorded commands. */
        WG_ENGINE_API void sync() noexcept;

    private:
        World&   m_world;
        ListKind m_list;
        Step     m_step;
        u64      m_order = 0; ///< Position of this run among all runs of the world.
    };

    /** @brief Run a list on the calling thread, one system after another. Each may use 256 KiB of scratch memory. */
    WG_ENGINE_API void run(World& world, ListKind list, const Step& step) noexcept;

} // namespace wmoge::ecs
