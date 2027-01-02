// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/platform_services.hpp>

#include "glfw/glfw_window_system_internal.hpp"

#include <wmoge/di/service_registry.hpp>
#include <wmoge/platform/window_system.hpp>

namespace wmoge::platform {

    void register_window_system(di::ServiceRegistry& registry, const WindowSystemDesc& desc) {
        registry.bind<WindowSystem>().to<GlfwWindowSystem>().with(desc.memory_domain).lifecycle(desc);
    }

} // namespace wmoge::platform
