// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/ddc/manifest_builder.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <vector>

namespace wmoge::cooking {

    /**
     * @brief Combine cooked assets into `<name>.wgpak` and `<name>.wgmanifest` in a folder.
     *
     * Equal assets and names give equal files in any order. Existing files are replaced only after everything was
     * written. Return false after adding all problems to the diagnostics.
     */
    [[nodiscard]] bool write_package(
        io::FileSystem&                     files,
        std::vector<ddc::CookedEntry>&      entries,
        const std::vector<ddc::PublicName>& names,
        StringView                          folder,
        StringView                          name,
        serialization_tools::Diagnostics&   diagnostics
    );

} // namespace wmoge::cooking
