// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace wmoge::shader_tools {

    /** @brief Engine shaders that are combined with generated code. */
    struct TemplateOptions {
        std::string                        name;      ///< Module or project of the generated code.
        std::filesystem::path              generated; ///< Output directory of the generation. Must be current.
        std::vector<std::filesystem::path> inputs;    ///< All declarations, including the ones they include.
        std::vector<std::filesystem::path> include_directories;
        std::filesystem::path              dxc; ///< Library or folder. Empty searches the Vulkan SDK.
    };

    /** @brief One pass with the values of its options. */
    struct TemplatePass {
        std::string shader;
        std::string pass;
        u32         option_index = 0; ///< From the generated header.
    };

    /**
     * @brief Compiles engine shaders in which one file is replaced with the code of a graph.
     *
     * @par Thread safety
     * `compile` can run on any number of threads after `open`.
     */
    class TemplateCompiler {
    public:
        TemplateCompiler();
        ~TemplateCompiler();

        TemplateCompiler(const TemplateCompiler&)            = delete;
        TemplateCompiler& operator=(const TemplateCompiler&) = delete;

        /** @brief Read all shaders. Return an empty diagnostic on success, which includes a missing compiler. */
        [[nodiscard]] std::string open(const TemplateOptions& options);

        /** @brief Hash of some shaders with the files they include, and of the version of the compiler. */
        [[nodiscard]] u64 get_hash(const std::vector<std::string>& shaders) const;

        /**
         * @brief Create a library with the given passes and without debug information.
         * @param replaced_file Name of the file whose contents `code` replaces.
         * @return An empty diagnostic on success.
         */
        [[nodiscard]] std::string compile(
            const std::string&               replaced_file,
            const std::string&               code,
            const std::vector<TemplatePass>& passes,
            std::string&                     out_library
        ) const;

    private:
        struct Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace wmoge::shader_tools
