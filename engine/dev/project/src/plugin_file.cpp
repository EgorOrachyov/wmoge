// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/project/plugin_file.hpp>

#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/document.hpp>

namespace wmoge::project {

    bool parse_plugin_file(
        const std::string&                file,
        const std::string&                text,
        PluginFileSource&                 out_plugin,
        serialization_tools::Diagnostics& diagnostics
    ) {
        serialization_tools::Document document;
        return document.parse(file, text, diagnostics)
               && document.read(reflection::ObjectView(out_plugin), diagnostics);
    }

    std::string_view to_string(PluginDomain domain) noexcept {
        switch (domain) {
            case PluginDomain::Runtime:
                return "runtime";
            case PluginDomain::Dev:
                return "dev";
            case PluginDomain::Editor:
                return "editor";
        }

        return {};
    }

} // namespace wmoge::project
