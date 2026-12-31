// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/optional.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/dynamic_library.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace wmoge::shader_tools {

    /** @brief One call of the compiler. */
    struct DxcInput {
        std::string              file; ///< Name in diagnostics, in UTF-8.
        std::string              source;
        std::vector<std::string> arguments;
    };

    /** @brief File that the code can include. */
    struct IncludeFile {
        std::string path; ///< Absolute, in UTF-8 with forward slashes.
        std::string text;
    };

    /**
     * @brief DXC loaded from the Vulkan SDK.
     *
     * @par Thread safety
     * `compile` can run on any number of threads.
     */
    class DxcCompiler {
    public:
        /** @brief Load the library from a file or folder, or from the Vulkan SDK if the path is empty. */
        [[nodiscard]] std::string load(const std::filesystem::path& path);

        /** @brief Only the given files can be included. Return the diagnostics of the compiler on failure. */
        [[nodiscard]] std::string
        compile(const DxcInput& input, const std::vector<IncludeFile>& includes, std::string& out_code) const;

        /** @brief Name and exact version, which is part of the cache key. */
        [[nodiscard]] const std::string& get_version() const { return m_version; }

    private:
        [[nodiscard]] std::string query_version();

    private:
        Optional<platform::DynamicLibrary> m_library;
        void*                              m_create = nullptr;
        std::string                        m_version;
    };

} // namespace wmoge::shader_tools
