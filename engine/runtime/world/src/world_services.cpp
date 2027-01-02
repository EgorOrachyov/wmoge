// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/world_services.hpp>

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/schema/schema_services.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/world_manager.hpp>

namespace wmoge::world {

    void register_services(
        di::ServiceRegistry&    registry,
        const WorldManagerDesc& desc,
        const SceneAssetsDesc&  assets_desc,
        MemoryDomainId          memory_domain
    ) {
        registry.bind<SceneAssets>()
            .to_self()
            .with<asset::LoaderRegistry, schema::TypeRegistry>(memory_domain)
            .lifecycle(assets_desc);
        registry.require<SceneAssets>();
        registry.bind<WorldManager>()
            .to_self()
            .with<asset::AssetSystem, SceneAssets, jobs::JobSystem>(memory_domain)
            .lifecycle(desc);
    }

} // namespace wmoge::world
