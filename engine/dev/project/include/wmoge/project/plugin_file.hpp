// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/project/plugin_file_source.generated.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <string_view>

namespace wmoge::project {

    /** @brief Read the text of a `.wgplugin` file. Return false if there was any problem. */
    [[nodiscard]] bool parse_plugin_file(
        const std::string&                file,
        const std::string&                text,
        PluginFileSource&                 out_plugin,
        serialization_tools::Diagnostics& diagnostics
    );

    /** @brief Folder of a domain below `plugins/`, equal to its name in CMake. */
    [[nodiscard]] std::string_view to_string(PluginDomain domain) noexcept;

} // namespace wmoge::project
