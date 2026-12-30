// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace wmoge::schema_tools {

    /** @brief Inputs and outputs of one module compilation. */
    struct Options {
        std::string                        module;        ///< Module name, used in paths and generated functions.
        std::filesystem::path              output;        ///< Directory of the generated files.
        std::vector<std::filesystem::path> inputs;        ///< Schema files. Imports are added automatically.
        bool                               check = false; ///< Report outdated files instead of writing them.
    };

    /** @brief Compile one module, returning an empty diagnostic on success. */
    [[nodiscard]] std::string compile(const Options& options);

} // namespace wmoge::schema_tools
