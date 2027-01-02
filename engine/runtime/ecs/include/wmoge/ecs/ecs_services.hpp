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

    namespace ecs {
        class Registry;
    } // namespace ecs

    template<>
    struct di::ServiceTraits<ecs::Registry> {
        static constexpr StringView NAME = "ecs.registry";
    };

} // namespace wmoge

namespace wmoge::ecs {

    /** @brief Bind the registry. It uses the bound Allocator, also for definitions and worlds. */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry);

} // namespace wmoge::ecs
