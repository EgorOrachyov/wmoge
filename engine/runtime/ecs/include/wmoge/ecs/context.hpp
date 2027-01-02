// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/ecs/commands.hpp>
#include <wmoge/ecs/entity.hpp>

namespace wmoge::ecs {

    /** @brief Time and services of one run of a list. */
    struct Step {
        f32                         delta_time = 0.0f;    ///< Seconds.
        u64                         tick       = 0;       ///< Number of the simulation step, or of the next one.
        const di::ServiceContainer* services   = nullptr; ///< Outlives the run. Null offers no services.
        bool                        is_active  = true;    ///< Otherwise, only systems with `runs_inactive` run.
    };

    /** @brief State of a running system. Valid only during its call. */
    class Context {
    public:
        Context(
            const Step&          step,
            World&               world,
            detail::CommandList& commands,
            ScratchAllocator&    scratch,
            u32                  worker_index
        ) noexcept
            : delta_time(step.delta_time),
              tick(step.tick),
              m_services(step.services),
              m_world(world),
              m_commands(world, commands),
              m_scratch(scratch),
              m_worker_index(worker_index) {}

        Context(const Context&)            = delete;
        Context& operator=(const Context&) = delete;

        /** @brief Record structural changes for the next `sync`. */
        [[nodiscard]] Commands& commands() noexcept { return m_commands; }

        /** @brief Temporary memory, reset when the system returns. */
        [[nodiscard]] ScratchAllocator& scratch() const noexcept { return m_scratch; }

        /** @brief Number of the thread, which selects its own part of shared memory. Zero without jobs. */
        [[nodiscard]] u32 get_worker_index() const noexcept { return m_worker_index; }

        /** @brief Whether an entity exists. Recorded commands do not count. */
        [[nodiscard]] WG_ENGINE_API bool contains(Entity entity) const noexcept;

        /** @brief Return the group of an entity, or nothing if it does not exist. Recorded commands do not count. */
        [[nodiscard]] WG_ENGINE_API wmoge::Optional<EntityGroup> find_group(Entity entity) const noexcept;

        /** @brief Access a thread-safe service declared with ServiceRegistry::require. */
        template<di::ServiceContract T>
        [[nodiscard]] T& get_service() const noexcept {
            WG_VERIFY(m_services, "This world runs without services");
            return m_services->get<T>();
        }

        const f32 delta_time; ///< Seconds.
        const u64 tick;       ///< Number of the simulation step, or of the next one outside of `tick`.

    private:
        const di::ServiceContainer* m_services;
        const World&                m_world;
        Commands                    m_commands;
        ScratchAllocator&           m_scratch;
        u32                         m_worker_index;
    };

} // namespace wmoge::ecs
