// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::plugin {

    class PluginContext;

    /** @brief Raise it whenever the structure of PluginDesc changes. */
    inline constexpr u32 PLUGIN_LAYOUT_VERSION = 1;

    /** @brief Constant data that a plugin exports. Both functions are optional and run on the main thread. */
    struct PluginDesc {
        u32         layout_version = PLUGIN_LAYOUT_VERSION; ///< Always first and read before all other fields.
        const char* build_id       = WG_BUILD_ID;
        const char* name           = nullptr;
        Status (*register_types)(PluginContext& context)    = nullptr; ///< Add schema types, before settings are read.
        Status (*register_services)(PluginContext& context) = nullptr; ///< Bind services with their settings.
    };

    /** @brief Entry point of one plugin. */
    using PluginEntry = const PluginDesc* (*)() noexcept;

} // namespace wmoge::plugin

#if WG_BUILD_SHARED && defined(_WIN32)
    #define WG_DETAIL_PLUGIN_EXPORT __declspec(dllexport)
#elif WG_BUILD_SHARED
    #define WG_DETAIL_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
    #define WG_DETAIL_PLUGIN_EXPORT
#endif

/**
 * @brief Define the entry point `wmoge_plugin_<name>` at global scope. Designated initializers of PluginDesc follow the
 * name, such as `WG_PLUGIN(rhi_vulkan, .register_services = &register_plugin_services);`.
 */
#define WG_PLUGIN(plugin_name, ...)                                                                                    \
    extern "C" WG_DETAIL_PLUGIN_EXPORT const ::wmoge::plugin::PluginDesc* wmoge_plugin_##plugin_name() noexcept {      \
        static constexpr ::wmoge::plugin::PluginDesc DESC{.name = #plugin_name, __VA_ARGS__};                          \
        return &DESC;                                                                                                  \
    }                                                                                                                  \
    static_assert(true)
