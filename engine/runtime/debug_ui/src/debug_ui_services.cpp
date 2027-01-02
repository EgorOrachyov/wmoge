// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/debug_ui_services.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/di/core_services.hpp>
    #include <wmoge/di/service_registry.hpp>

namespace wmoge::debug_ui {

    void register_services(di::ServiceRegistry& registry) {
        registry.bind<DebugMenu>().to_self().with<Allocator>().lifecycle(DebugMenuDesc{});
    }

} // namespace wmoge::debug_ui

#endif
