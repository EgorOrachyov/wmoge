// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "gpu_host.hpp"

#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/light_baking/gpu_light_baker.hpp>
#include <wmoge/material_tools/material_types.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/project/project_file.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

    /** @brief Return the folder of this program, which also has the engine assets and the compiled shaders. */
    [[nodiscard]] std::string get_program_folder() {
        std::array<char, 4096> buffer;
        const auto             path = wmoge::platform::get_known_path(wmoge::platform::KnownFolder::Executable, buffer);
        return path ? std::string(path.value()) : std::string(".");
    }

    /** @brief Return the engine shaders of an installed SDK, or an empty path for those of this build. */
    [[nodiscard]] std::filesystem::path get_shader_sources(const std::string& program_folder) {
        const std::filesystem::path program(std::u8string(program_folder.begin(), program_folder.end()));
        const std::filesystem::path installed = program / "../../share/wmoge";
        std::error_code             error;
        return std::filesystem::is_directory(installed / "shaders", error) ? installed : std::filesystem::path();
    }

    /** @brief Return the material passes for the renderers of a project, or nothing after reporting a problem. */
    [[nodiscard]] std::optional<wmoge::render::MaterialPasses> get_passes(const std::filesystem::path& project_folder) {
        std::vector<std::filesystem::path> files;
        std::error_code                    error;
        for (std::filesystem::directory_iterator it(project_folder, error), end; it != end && !error;
             it.increment(error)) {
            if (it->path().extension() == ".wgame") {
                files.push_back(it->path());
            }
        }

        wmoge::app::ProjectDescSource project;
        if (files.size() == 1) {
            const std::u8string                     native = files[0].u8string();
            const std::string                       name(native.begin(), native.end());
            std::ifstream                           input(files[0], std::ios::binary);
            const std::string                       text{std::istreambuf_iterator<char>(input), {}};
            wmoge::serialization_tools::Diagnostics diagnostics;
            if (!wmoge::project::parse_project_file(name, text, project, diagnostics)) {
                std::cerr << diagnostics.to_string();
                return std::nullopt;
            }
        } // Folders with content but without a project use all renderers.

        const std::vector<wmoge::StringView> names(project.renderers.begin(), project.renderers.end());
        const auto                           passes = wmoge::render::get_material_passes(names);
        if (!passes) {
            std::cerr << "the project names an unknown renderer. The engine has: deferred, preview\n";
            return std::nullopt;
        }

        return passes.value();
    }

} // namespace

/** Imports, cooks and packages the assets of a project. */
int main(int argc, char** argv) {
    const std::vector<std::string> arguments(argv + (argc > 0), argv + argc);
    const auto                     passes = get_passes(arguments.size() > 1 ? arguments[1] : std::string());
    if (!passes) {
        return 1;
    }

    const std::string program_folder = get_program_folder();

    // Register further asset types, components, importers and processors here.
    const wmoge::light_baking::GpuLightBaker   light_baker({.shader_folder = program_folder + "/shaders"});
    wmoge::scene_tools::ComponentRegistry      components;
    const wmoge::scene_tools::SceneTypes       scene_types(components, &light_baker);
    const wmoge::mesh_tools::MeshTypes         mesh_types;
    const wmoge::texture_tools::TextureTypes   texture_types;
    const wmoge::material_tools::MaterialTypes material_types(
        {.passes = *passes, .engine = get_shader_sources(program_folder)}
    );
    wmoge::asset_tools::ImporterRegistry    importers;
    wmoge::asset_tools::AssetTypeRegistry   types;
    wmoge::cooking::ProcessorRegistry       processors;
    wmoge::serialization_tools::Diagnostics diagnostics;
    if (!components.add_engine_components(diagnostics) || !scene_types.add_to(types, processors, diagnostics)
        || !mesh_types.add_to(types, importers, processors, diagnostics)
        || !texture_types.add_to(types, importers, processors, diagnostics)
        || !material_types.add_to(types, processors, diagnostics)) {
        std::cerr << diagnostics.to_string();
        return 1;
    }

    wmoge::cooking::GpuWorker gpu(&wmoge::asset_tool::create_gpu_host);
    return wmoge::cooking::run_asset_tool(
        arguments,
        {.types = types, .importers = importers, .processors = processors, .gpu = &gpu, .engine = program_folder},
        std::cout,
        std::cerr
    );
}
