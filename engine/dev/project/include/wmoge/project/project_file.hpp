// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/app/project_desc_source.generated.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::project {

    /** @brief Read the text of a `.wgame` file. Return false if there was any problem. */
    [[nodiscard]] bool parse_project_file(
        const std::string&                file,
        const std::string&                text,
        app::ProjectDescSource&           out_project,
        serialization_tools::Diagnostics& diagnostics
    );

    /** @brief Convert a project to the file that `app::CookedProjectLoader` reads. */
    [[nodiscard]] bool cook_project(
        app::ProjectDescSource&           project,
        std::vector<byte>&                out_file,
        serialization_tools::Diagnostics& diagnostics
    );

} // namespace wmoge::project
