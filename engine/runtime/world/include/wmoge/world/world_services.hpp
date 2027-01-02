// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace world {
        class SceneAssets;
        class WorldManager;
        struct SceneAssetsDesc;
        struct WorldManagerDesc;
    } // namespace world

    template<>
    struct di::ServiceTraits<world::SceneAssets> {
        static constexpr StringView NAME = "world.scene_assets";
    };

    template<>
    struct di::ServiceTraits<world::WorldManager> {
        static constexpr StringView NAME = "world.world_manager";
    };

} // namespace wmoge

namespace wmoge::world {

    /**
     * @brief Register the world manager and the loaders of scenes, regions and prefabs.
     *
     * Call it before asset::register_services, so that the loaders are created first and outlive the asset system.
     * SceneAssets is a root, because `spawn` needs it in systems.
     */
    WG_ENGINE_API void register_services(
        di::ServiceRegistry&    registry,
        const WorldManagerDesc& desc,
        const SceneAssetsDesc&  assets_desc,
        MemoryDomainId          memory_domain = 0
    );

} // namespace wmoge::world
