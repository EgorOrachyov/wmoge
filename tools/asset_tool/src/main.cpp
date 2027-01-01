// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/material_tools/material_types.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

#include <iostream>
#include <string>
#include <vector>

/** Imports, cooks and packages the assets of a project. */
int main(int argc, char** argv) {
    // Register further asset types, components, importers and processors here.
    wmoge::scene_tools::ComponentRegistry      components;
    const wmoge::scene_tools::SceneTypes       scene_types(components);
    const wmoge::mesh_tools::MeshTypes         mesh_types;
    const wmoge::texture_tools::TextureTypes   texture_types;
    const wmoge::material_tools::MaterialTypes material_types;
    wmoge::asset_tools::ImporterRegistry       importers;
    wmoge::asset_tools::AssetTypeRegistry      types;
    wmoge::cooking::ProcessorRegistry          processors;
    wmoge::serialization_tools::Diagnostics    diagnostics;
    if (!components.add_engine_components(diagnostics) || !scene_types.add_to(types, processors, diagnostics)
        || !mesh_types.add_to(types, importers, processors, diagnostics)
        || !texture_types.add_to(types, importers, processors, diagnostics)
        || !material_types.add_to(types, processors, diagnostics)) {
        std::cerr << diagnostics.to_string();
        return 1;
    }

    const std::vector<std::string> arguments(argv + (argc > 0), argv + argc);
    return wmoge::cooking::run_asset_tool(arguments, {types, importers, processors}, std::cout, std::cerr);
}
