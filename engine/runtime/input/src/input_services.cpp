// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/input/input_services.hpp>
#include <wmoge/input/input_system.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/io_services.hpp>

namespace wmoge::input {

    void register_services(di::ServiceRegistry& registry, const InputSystemDesc& desc) {
        registry.bind<InputSystem>()
            .to_self()
            .with<Allocator, io::FileSystem, io::AsyncIo, config::Settings>()
            .lifecycle(desc);
    }

} // namespace wmoge::input
