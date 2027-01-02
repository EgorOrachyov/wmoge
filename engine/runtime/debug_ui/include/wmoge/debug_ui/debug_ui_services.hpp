// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/export.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace debug_ui {
        class DebugMenu;
    } // namespace debug_ui

    namespace di {
        class ServiceRegistry;
    } // namespace di

    template<>
    struct di::ServiceTraits<debug_ui::DebugMenu> {
        static constexpr StringView NAME = "debug_ui.debug_menu";
    };

} // namespace wmoge

namespace wmoge::debug_ui {

    /** @brief Register the menu. Other modules then add their panels with their own `register_debug_ui`. */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry);

} // namespace wmoge::debug_ui

#endif
