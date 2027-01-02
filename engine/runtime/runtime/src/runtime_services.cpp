// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/debug_ui/debug_ui_services.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/ecs_services.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/runtime/runtime.hpp>
#include <wmoge/runtime/runtime_services.hpp>
#include <wmoge/world/world_services.hpp>

namespace wmoge::runtime {

    void register_services(di::ServiceRegistry& registry, const RuntimeDesc& desc) {
        registry.bind<jobs::JobRegistry>().to_self().with<Allocator>().lifecycle(jobs::JobRegistryDesc{});
        registry.bind<Runtime>()
            .to_self()
            .with<
                Allocator,
                io::FileSystem,
                config::Settings,
                ecs::Registry,
                jobs::JobRegistry,
                jobs::JobSystem,
                asset::AssetSystem,
                world::WorldManager
#if WG_ENABLE_NON_RETAIL
                ,
                di::Maybe<debug_ui::DebugMenu>
#endif
                >()
            .lifecycle(desc);
    }

} // namespace wmoge::runtime
