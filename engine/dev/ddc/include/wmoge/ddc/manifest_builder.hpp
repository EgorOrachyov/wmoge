// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset/manifest_source.generated.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::ddc {

    /** @brief One `.wgcooked` file with its table. */
    struct CookedEntry {
        std::string path{};
        CookedTable table{};
    };

    /** @brief Lets code find an asset without a reference. */
    struct PublicName {
        std::string    name{};
        asset::AssetId asset{};
    };

    /** @brief Position of the compressed blocks. */
    enum class ManifestLayout : u8 {
        OnePackage, ///< One package with the blocks of all assets in the order of their IDs.
        LooseFiles, ///< Every `.wgcooked` file is a package.
    };

    /**
     * @brief Sort the entries by ID and describe them in a manifest.
     * Return false after adding every duplicate, missing or wrong reference to the diagnostics.
     */
    [[nodiscard]] bool build_manifest(
        std::vector<CookedEntry>&         entries,
        const std::vector<PublicName>&    names,
        ManifestLayout                    layout,
        asset::ManifestSource&            out_manifest,
        serialization_tools::Diagnostics& diagnostics
    );

} // namespace wmoge::ddc
