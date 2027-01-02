// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/task.hpp>
#include <wmoge/world/world.hpp>

namespace wmoge::asset {

    class AssetSystem;

} // namespace wmoge::asset

namespace wmoge::jobs {

    class JobSystem;

} // namespace wmoge::jobs

namespace wmoge::world {

    class SceneAssets;

    namespace detail {

        /** @brief What all worlds share. */
        struct WorldContext {
            asset::AssetSystem&    assets;
            const SceneAssets&     scene_assets;
            jobs::JobSystem&       jobs;
            jobs::CompletionQueue& completions;
            PageAllocator&         pages;
            Allocator&             allocator;
        };

    } // namespace detail

    using WorldHandle = Handle<World>;

    struct WorldManagerDesc {
        u32   max_worlds             = 16;
        usize max_memory             = usize{1} << 30; ///< Bytes for the entities and messages of all worlds.
        u32   max_entities_per_frame = 8'192;          ///< Entities of regions that one world adds per update.
        u32   max_tasks              = 256;            ///< Files whose entities are prepared at the same time.
    };

    /**
     * @brief Owns all running worlds. They share assets, workers and memory, but no entities.
     *
     * @par Thread safety
     * Use from the main thread between frames, while no system runs.
     */
    class WorldManager {
    public:
        WG_ENGINE_API WorldManager(
            asset::AssetSystem& assets,
            const SceneAssets&  scene_assets,
            jobs::JobSystem&    jobs,
            MemoryDomainId      memory_domain = 0
        ) noexcept;
        ~WorldManager() { shutdown(); }

        WorldManager(const WorldManager&)            = delete;
        WorldManager& operator=(const WorldManager&) = delete;

        WG_ENGINE_API Status initialize(const WorldManagerDesc& desc) noexcept;

        /** @brief Destroy all worlds. */
        WG_ENGINE_API void shutdown() noexcept;

        /**
         * @brief Load, activate and unload regions of all worlds.
         *
         * Call it once per frame before AssetSystem::update. It first applies commands that wait for a `sync`, because
         * they can refer to prefabs that the asset system unloads afterwards.
         */
        WG_ENGINE_API void update() noexcept;

        /** @brief Create a world and start loading its scene. Return OutOfCapacity if no world is free. */
        [[nodiscard]] WG_ENGINE_API Result<WorldHandle> create(const WorldDesc& desc) noexcept;

        /** @brief Cancel loading, wait for the background work of this world and release it. */
        WG_ENGINE_API void destroy(WorldHandle world) noexcept;

        [[nodiscard]] World* find(WorldHandle world) noexcept { return m_worlds.find(world); }
        [[nodiscard]] World& get(WorldHandle world) noexcept { return m_worlds.get(world); }
        [[nodiscard]] usize get_world_count() const noexcept { return m_worlds.size(); }

        void set_paused(WorldHandle world, bool is_paused) noexcept { get(world).get_clock().set_paused(is_paused); }
        void set_time_scale(WorldHandle world, f32 scale) noexcept { get(world).get_clock().set_time_scale(scale); }

        /** @brief Call `function(WorldHandle, World&)` for every world. */
        template<typename Function>
        void for_each(Function&& function) {
            m_worlds.for_each(function);
        }

    private:
        void poll_tasks() noexcept;
        void close(World& world) noexcept;

    private:
        MemoryDomainId        m_memory_domain;
        SystemAllocator       m_allocator;
        PageAllocator         m_pages;
        jobs::CompletionQueue m_completions;
        detail::WorldContext  m_context;
        BoundedPool<World>    m_worlds;
        u32                   m_max_entities_per_frame = 0;
        bool                  m_is_initialized         = false;
    };

} // namespace wmoge::world
