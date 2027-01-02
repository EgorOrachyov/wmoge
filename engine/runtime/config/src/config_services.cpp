// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>

#include <wmoge/config/settings_store.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/io_services.hpp>

namespace wmoge::config {

    void register_services(di::ServiceRegistry& registry, Settings& settings, const SettingsStoreDesc& store_desc) {
        registry.bind<Settings>().to_instance(settings);
        registry.bind<SettingsStore>()
            .to_self()
            .with<Settings, io::AsyncIo>(store_desc.memory_domain)
            .lifecycle(store_desc);
    }

} // namespace wmoge::config
