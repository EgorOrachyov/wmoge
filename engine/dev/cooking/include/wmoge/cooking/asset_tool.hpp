// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/span.hpp>

#include <iosfwd>
#include <string>

namespace wmoge::cooking {

    /** @brief Types that a build of the asset tool supports. */
    struct AssetToolTypes {
        const asset_tools::AssetTypeRegistry& types;
        const asset_tools::ImporterRegistry&  importers;
        const ProcessorRegistry&              processors;
        GpuWorker*                            gpu = nullptr; ///< For baking.
        std::string                           engine{};      ///< Folder of the content root `engine`. Empty for none.
    };

    /**
     * @brief Run the command line of the asset tool and return its exit code.
     *
     * Zero means success, one a problem that was written to `errors` and two a wrong command line.
     *
     * @param arguments Command and its arguments, without the name of the program.
     */
    [[nodiscard]] int run_asset_tool(
        Span<const std::string> arguments,
        const AssetToolTypes&   types,
        std::ostream&           output,
        std::ostream&           errors
    );

} // namespace wmoge::cooking
