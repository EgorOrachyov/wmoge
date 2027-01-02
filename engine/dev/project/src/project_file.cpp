// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/project/project_file.hpp>

#include <wmoge/app/project.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/serialization_tools/document.hpp>

namespace wmoge::project {

    bool parse_project_file(
        const std::string&                file,
        const std::string&                text,
        app::ProjectDescSource&           out_project,
        serialization_tools::Diagnostics& diagnostics
    ) {
        serialization_tools::Document document;
        return document.parse(file, text, diagnostics)
               && document.read(reflection::ObjectView(out_project), diagnostics);
    }

    bool cook_project(
        app::ProjectDescSource&           project,
        std::vector<byte>&                out_file,
        serialization_tools::Diagnostics& diagnostics
    ) {
        std::vector<byte> block;
        if (!serialization_tools::cook_object(reflection::ObjectView(project), {}, block, diagnostics)) {
            return false;
        }

        if (project.plugins.size() > app::CookedProjectLoader::MAX_PLUGINS) {
            diagnostics.add(0, "plugins", "too many plugins");
            return false;
        }

        if (project.renderers.size() > app::CookedProjectLoader::MAX_RENDERERS) {
            diagnostics.add(0, "renderers", "too many renderers");
            return false;
        }

        out_file.resize(serialization::get_cooked_file_size(block));
        if (out_file.size() > app::CookedProjectLoader::MAX_FILE_SIZE
            || !serialization::write_cooked_file(block, out_file)) {
            diagnostics.add(0, {}, "the cooked project is too large");
            return false;
        }

        return true;
    }

} // namespace wmoge::project
