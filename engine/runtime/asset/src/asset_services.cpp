// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/schema/schema_services.hpp>

namespace wmoge::asset {

    void register_services(di::ServiceRegistry& registry, const AssetSystemDesc& desc, MemoryDomainId memory_domain) {
        registry.bind<LoaderRegistry>().to_self();
        registry.bind<AssetSystem>()
            .to_self()
            .with<io::AsyncIo, io::FileSystem, jobs::JobSystem, schema::TypeRegistry, LoaderRegistry>(memory_domain)
            .lifecycle(desc);
    }

} // namespace wmoge::asset
