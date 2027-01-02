// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace runtime {
        class Runtime;
        struct RuntimeDesc;
    } // namespace runtime

    template<>
    struct di::ServiceTraits<runtime::Runtime> {
        static constexpr StringView NAME = "runtime.runtime";
    };

} // namespace wmoge

namespace wmoge::runtime {

    /**
     * @brief Register the runtime and the registry of frame jobs. Requires the services of `io`, `config`, `ecs`,
     * `jobs`, `asset` and `world`. The program also adds the settings with `schema::register_runtime`.
     */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const RuntimeDesc& desc);

#if WG_ENABLE_NON_RETAIL
    /**
     * @brief Add the panels "Settings", "Frame", "Jobs", "Memory" and "Worlds" to the debug menu. The settings are
     * exported to `user:/live_changes.cfg`.
     */
    WG_ENGINE_API void register_debug_ui(di::ServiceRegistry& registry);
#endif

} // namespace wmoge::runtime
