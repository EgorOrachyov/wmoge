// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/ecs_services.hpp>

#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/registry.hpp>

namespace wmoge::ecs {

    void register_services(di::ServiceRegistry& registry) {
        registry.bind<Registry>().to_self().with<Allocator>();
    }

} // namespace wmoge::ecs
