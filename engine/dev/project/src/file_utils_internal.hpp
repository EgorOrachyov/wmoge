// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::project {

    /** @brief Return the sorted paths of all files with an extension in one folder, which may be absent. */
    [[nodiscard]] std::vector<std::string>
    find_files(io::FileSystem& files, const std::string& folder, StringView extension);

    [[nodiscard]] Result<std::string> read_text(io::FileSystem& files, const std::string& path);

    /** @brief Log all problems of a file. */
    void report(const serialization_tools::Diagnostics& diagnostics);

} // namespace wmoge::project
