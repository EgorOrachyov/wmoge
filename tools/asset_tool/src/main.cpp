// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_tool.hpp>

#include <iostream>
#include <string>
#include <vector>

/** Imports, cooks and packages the assets of a project. */
int main(int argc, char** argv) {
    // The engine has no asset types yet. Register them, their importers and processors here.
    const wmoge::asset_tools::AssetTypeRegistry types;
    const wmoge::asset_tools::ImporterRegistry  importers;
    const wmoge::cooking::ProcessorRegistry     processors;
    const std::vector<std::string>              arguments(argv + (argc > 0), argv + argc);
    return wmoge::cooking::run_asset_tool(arguments, {types, importers, processors}, std::cout, std::cerr);
}
