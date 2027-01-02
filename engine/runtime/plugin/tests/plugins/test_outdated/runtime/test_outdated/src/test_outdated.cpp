// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/plugin/plugin_desc.hpp>

/** Descriptor of a plugin from another engine build. */
extern "C" WG_DETAIL_PLUGIN_EXPORT const wmoge::plugin::PluginDesc* wmoge_plugin_test_outdated() noexcept {
    static constexpr wmoge::plugin::PluginDesc DESC{.build_id = "older engine", .name = "test_outdated"};
    return &DESC;
}
