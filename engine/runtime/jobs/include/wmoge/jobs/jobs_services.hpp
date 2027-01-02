// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace jobs {
        class JobRegistry;
        class JobSystem;
        struct JobSystemDesc;
    } // namespace jobs

    /** @brief Jobs of the frame, which `runtime` provides. World graphs have registries of their own. */
    template<>
    struct di::ServiceTraits<jobs::JobRegistry> {
        static constexpr StringView NAME = "jobs.frame_jobs";
    };

    template<>
    struct di::ServiceTraits<jobs::JobSystem> {
        static constexpr StringView NAME = "jobs.job_system";
    };

} // namespace wmoge

namespace wmoge::jobs {

    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const JobSystemDesc& desc);

} // namespace wmoge::jobs
