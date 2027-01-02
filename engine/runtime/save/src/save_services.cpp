// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_services.hpp>

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/save/save_system.hpp>

namespace wmoge::save {

    void register_services(di::ServiceRegistry& registry, const SaveSystemDesc& desc) {
        registry.bind<SaveSystem>()
            .to_self()
            .with<Allocator, io::FileSystem, io::AsyncIo, jobs::JobSystem, jobs::JobRegistry, config::Settings>()
            .lifecycle(desc);
    }

} // namespace wmoge::save
