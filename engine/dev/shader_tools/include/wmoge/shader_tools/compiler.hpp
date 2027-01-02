// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace wmoge::shader_tools {

    /** @brief Inputs and outputs of code generation for one set of shaders. */
    struct GenerateOptions {
        std::string                        name;          ///< Module or project, used in include paths.
        std::filesystem::path              output;        ///< The `generated` directory of the owner.
        std::vector<std::filesystem::path> inputs;        ///< All declarations, including the ones they include.
        bool                               check = false; ///< Report outdated files instead of writing them.
    };

    struct BuildOptions {
        std::string                        name;
        std::filesystem::path              generated; ///< Output directory of the generation. Must be current.
        std::vector<std::filesystem::path> inputs;
        std::vector<std::filesystem::path> include_directories;
        std::filesystem::path              output;               ///< The library.
        std::filesystem::path              cache_directory;      ///< Deleting it is always safe.
        std::filesystem::path              dxc;                  ///< Library or folder. Empty searches the Vulkan SDK.
        bool                               strip        = false; ///< Remove names and source, for Shipping.
        u32                                thread_count = 0;     ///< Zero uses every hardware thread.
    };

    struct PassReport {
        std::string name; ///< "shader.pass".
        u32         variant_count = 0;
        u32         stage_count   = 0;
        u32         compiled      = 0; ///< Stages that were not in the cache.
        f64         seconds       = 0; ///< Sum over all threads.
    };

    struct BuildReport {
        std::string             compiler; ///< Name and exact version.
        std::vector<PassReport> passes;
    };

    /** @brief Generate HLSL and C++. Needs no DXC. Return an empty diagnostic on success. */
    [[nodiscard]] std::string generate(const GenerateOptions& options);

    /** @brief Compile all variants into one library. Return an empty diagnostic on success. */
    [[nodiscard]] std::string build(const BuildOptions& options, BuildReport& out_report);

} // namespace wmoge::shader_tools
