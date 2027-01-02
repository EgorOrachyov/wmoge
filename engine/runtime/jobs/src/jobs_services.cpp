// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/jobs_services.hpp>

#include <wmoge/di/service_registry.hpp>
#include <wmoge/jobs/job_system.hpp>

namespace wmoge::jobs {

    void register_services(di::ServiceRegistry& registry, const JobSystemDesc& desc) {
        registry.bind<JobSystem>().to_self().with(desc.memory_domain).lifecycle(desc);
    }

} // namespace wmoge::jobs
