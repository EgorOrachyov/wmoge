// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/world_manager.hpp>

#include "world_loader_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/world/scene_assets.hpp>

#include <chrono>

namespace wmoge::world {

    WorldManager::WorldManager(
        asset::AssetSystem& assets,
        const SceneAssets&  scene_assets,
        jobs::JobSystem&    jobs,
        MemoryDomainId      memory_domain
    ) noexcept
        : m_memory_domain(memory_domain),
          m_allocator(memory_domain),
          m_context{assets, scene_assets, jobs, m_completions, m_pages, m_allocator},
          m_worlds(m_allocator) {}

    Status WorldManager::initialize(const WorldManagerDesc& desc) noexcept {
        WG_VERIFY(!m_is_initialized);
        if (!desc.max_worlds || !desc.max_entities_per_frame || !desc.max_tasks) {
            return StatusCode::InvalidArgument;
        }

        WG_TRY(m_pages.initialize({
            .page_size      = ecs::WORLD_PAGE_SIZE,
            .page_alignment = ecs::MAX_ALIGNMENT,
            .max_pages      = desc.max_memory / ecs::WORLD_PAGE_SIZE,
            .domain         = m_memory_domain,
        }));
        m_is_initialized         = true;
        m_max_entities_per_frame = desc.max_entities_per_frame;
        WG_TRY(m_completions.initialize({.allocator = m_allocator, .capacity = desc.max_tasks}));
        return m_worlds.try_reserve(desc.max_worlds, WG_ALLOC_META("worlds"));
    }

    void WorldManager::shutdown() noexcept {
        if (m_is_initialized) {
            m_worlds.for_each([this](WorldHandle, World& world) { close(world); });
            m_worlds.release();
            m_pages.shutdown();
            m_is_initialized = false;
        }
    }

    void WorldManager::update() noexcept {
        WG_PROFILE_SCOPE("world update");
        poll_tasks();
        m_worlds.for_each([this](WorldHandle, World& world) { world.m_loader->update(m_max_entities_per_frame); });
    }

    Result<WorldHandle> WorldManager::create(const WorldDesc& desc) noexcept {
        const WorldHandle world = m_worlds.try_emplace(m_context, desc);
        if (!world) {
            return Status(StatusCode::OutOfCapacity);
        }

        return world;
    }

    void WorldManager::destroy(WorldHandle world) noexcept {
        close(m_worlds.get(world));
        m_worlds.destroy(world);
    }

    void WorldManager::poll_tasks() noexcept {
        jobs::Completion completions[64];
        while (const usize count = m_completions.poll(completions)) {
            for (const jobs::Completion& completion : Span<const jobs::Completion>(completions).first(count)) {
                reinterpret_cast<detail::FileContent*>(static_cast<uptr>(completion.user_data))
                    ->complete(completion.status);
            }
        }
    }

    /** @brief Finish the background work of a world. The results of other worlds are kept as well. */
    void WorldManager::close(World& world) noexcept {
        world.m_loader->cancel_tasks();
        for (poll_tasks(); world.m_loader->is_busy(); poll_tasks()) {
            static_cast<void>(m_completions.wait(std::chrono::milliseconds(10)));
        }
    }

} // namespace wmoge::world
