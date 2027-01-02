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

    namespace config {
        class Settings;
        class SettingsStore;
        struct SettingsStoreDesc;
    } // namespace config

    template<>
    struct di::ServiceTraits<config::Settings> {
        static constexpr StringView NAME = "config.settings";
    };

    template<>
    struct di::ServiceTraits<config::SettingsStore> {
        static constexpr StringView NAME = "config.settings_store";
    };

} // namespace wmoge

namespace wmoge::config {

    /** @brief Lend loaded settings to the services and register the store. Requires `io::AsyncIo`. */
    WG_ENGINE_API void
    register_services(di::ServiceRegistry& registry, Settings& settings, const SettingsStoreDesc& store_desc);

} // namespace wmoge::config
