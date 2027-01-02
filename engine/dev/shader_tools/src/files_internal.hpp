// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <filesystem>
#include <string>

namespace wmoge::shader_tools {

    /** @brief Return false if the file cannot be read. */
    [[nodiscard]] bool read_file(const std::filesystem::path& path, std::string& out_text);

    /**
     * @brief Replace a file atomically and create missing folders. An equal file keeps its timestamp.
     * Return an empty diagnostic on success.
     */
    [[nodiscard]] std::string write_file(const std::filesystem::path& path, const std::string& contents);

    /** @brief Absolute UTF-8 path with forward slashes. */
    [[nodiscard]] std::string to_utf8(const std::filesystem::path& path);

    [[nodiscard]] std::filesystem::path from_utf8(const std::string& path);

} // namespace wmoge::shader_tools
