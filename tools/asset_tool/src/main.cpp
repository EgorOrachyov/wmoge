// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "gpu_host.hpp"

#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/light_baking/gpu_light_baker.hpp>
#include <wmoge/material_tools/material_types.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

#include <array>
#include <iostream>
#include <string>
#include <vector>

namespace {

    /** @brief Return the folder of the compiled shaders beside this program. */
    [[nodiscard]] std::string get_shader_folder() {
        std::array<char, 4096> buffer;
        const auto             path = wmoge::platform::get_known_path(wmoge::platform::KnownFolder::Executable, buffer);
        return (path ? std::string(path.value()) : std::string(".")) + "/shaders";
    }

} // namespace

/** Imports, cooks and packages the assets of a project. */
int main(int argc, char** argv) {
    // Register further asset types, components, importers and processors here.
    const wmoge::light_baking::GpuLightBaker   light_baker({.shader_folder = get_shader_folder()});
    wmoge::scene_tools::ComponentRegistry      components;
    const wmoge::scene_tools::SceneTypes       scene_types(components, &light_baker);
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
    wmoge::cooking::GpuWorker      gpu(&wmoge::asset_tool::create_gpu_host);
    return wmoge::cooking::run_asset_tool(
        arguments,
        {.types = types, .importers = importers, .processors = processors, .gpu = &gpu},
        std::cout,
        std::cerr
    );
}
