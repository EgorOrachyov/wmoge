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

    namespace platform {
        class CommandLine;
        class WindowSystem;
        struct WindowSystemDesc;
    } // namespace platform

    template<>
    struct di::ServiceTraits<platform::CommandLine> {
        static constexpr StringView NAME = "platform.command_line";
    };

    template<>
    struct di::ServiceTraits<platform::WindowSystem> {
        static constexpr StringView NAME = "platform.window_system";
    };

} // namespace wmoge

namespace wmoge::platform {

    /** @brief Register the native window system. Headless applications leave it out. */
    WG_ENGINE_API void register_window_system(di::ServiceRegistry& registry, const WindowSystemDesc& desc);

} // namespace wmoge::platform
