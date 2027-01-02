// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace asset {
        class AssetSystem;
        class LoaderRegistry;
        struct AssetSystemDesc;
    } // namespace asset

    template<>
    struct di::ServiceTraits<asset::LoaderRegistry> {
        static constexpr StringView NAME = "asset.loader_registry";
    };

    template<>
    struct di::ServiceTraits<asset::AssetSystem> {
        static constexpr StringView NAME = "asset.asset_system";
    };

} // namespace wmoge

namespace wmoge::asset {

    /**
     * @brief Register the loader registry and the asset system.
     * The source is opened before and outlives the container. Services that depend on the registry add their loaders
     * during initialization.
     */
    WG_ENGINE_API void
    register_services(di::ServiceRegistry& registry, const AssetSystemDesc& desc, MemoryDomainId memory_domain = 0);

#if WG_ENABLE_NON_RETAIL
    /** @brief Add the panel "Assets" about loading and files to the debug menu. */
    WG_ENGINE_API void register_debug_ui(di::ServiceRegistry& registry);
#endif

} // namespace wmoge::asset
