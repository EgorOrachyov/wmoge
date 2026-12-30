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
    struct Options {
        std::string                        module;
        std::filesystem::path              output;
        std::vector<std::filesystem::path> inputs;
        bool                               check{};
    };

    /** @brief Compile one module, returning an empty diagnostic on success. */
    [[nodiscard]] std::string compile(const Options& options);
} // namespace wmoge::schema_tools
