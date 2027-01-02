// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace wmoge::schema_tools {

    /** @brief Another module whose schemas can be imported. */
    struct ModuleSchemas {
        std::string           name;
        std::filesystem::path directory;         ///< The `schemas` directory of the module.
        bool                  is_direct = false; ///< Dependency of the compiled module, not only of an imported one.
    };

    /** @brief Inputs and outputs of one module compilation. */
    struct Options {
        std::string                        module;          ///< Module name, used in paths and generated functions.
        std::filesystem::path              output;          ///< Directory of the generated files.
        std::vector<std::filesystem::path> inputs;          ///< Schema files. Imports are added automatically.
        bool                               check = false;   ///< Report outdated files instead of writing them.
        std::vector<ModuleSchemas>         modules{};       ///< All modules that schemas may import from.
        std::string                        export_macro{};  ///< Marks generated functions. Empty for engine modules.
        std::string                        export_header{}; ///< Include path of the header with the macro.
    };

    /** @brief Compile one module, returning an empty diagnostic on success. */
    [[nodiscard]] std::string compile(const Options& options);

} // namespace wmoge::schema_tools
