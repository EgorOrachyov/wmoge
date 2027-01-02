// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/file_system.hpp>
#include <wmoge/project/input_loader.hpp>
#include <wmoge/project/project_file.hpp>
#include <wmoge/project/runtime_loader.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

    using namespace wmoge;
    using serialization_tools::Diagnostics;

    [[nodiscard]] bool write_file(const std::filesystem::path& path, const std::vector<byte>& file) {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        output.close();
        if (!output) {
            std::cerr << path << ": cannot write the file\n";
        }

        return static_cast<bool>(output);
    }

    [[nodiscard]] bool cook_project_file(const char* input_path, const std::filesystem::path& output_path) {
        std::ifstream input(input_path, std::ios::binary);
        if (!input) {
            std::cerr << input_path << ": cannot open the file\n";
            return false;
        }

        const std::string      text{std::istreambuf_iterator<char>(input), {}};
        app::ProjectDescSource project;
        Diagnostics            diagnostics;
        std::vector<byte>      file;
        if (!project::parse_project_file(input_path, text, project, diagnostics)
            || !project::cook_project(project, file, diagnostics)) {
            std::cerr << diagnostics.to_string();
            return false;
        }

        return write_file(output_path, file);
    }

    [[nodiscard]] bool add_root(io::FileSystem& files, StringView name, const std::filesystem::path& folder) {
        const std::u8string path = std::filesystem::absolute(folder).generic_u8string();
        const StringView    text(reinterpret_cast<const char*>(path.data()), path.size());
        if (!files.add_root({.name = name, .folder = text})) {
            std::cerr << folder << ": cannot open the folder\n";
            return false;
        }

        return true;
    }

    /** @brief Cook the lists of the runtime and the actions of the player, which a project may lack. */
    [[nodiscard]] bool
    cook_yaml_files(const char* project_path, const char* engine_folder, const std::filesystem::path& output) {
        std::filesystem::path folder = std::filesystem::path(project_path).parent_path();
        if (folder.empty()) {
            folder = ".";
        }

        io::FileSystem           files;
        std::vector<Diagnostics> problems;
        std::vector<Diagnostics> input_problems;
        std::vector<byte>        runtime_file;
        std::vector<byte>        input_file;
        if (!files.initialize({}) || !add_root(files, "project", folder) || !add_root(files, "engine", engine_folder)) {
            return false;
        }

        // Report the problems of all files.
        const bool is_runtime_valid = project::cook_runtime_files(files, runtime_file, problems);
        const bool is_input_valid   = project::cook_input_files(files, input_file, input_problems);
        problems.insert(problems.end(), input_problems.begin(), input_problems.end());
        for (const Diagnostics& problem : problems) {
            std::cerr << problem.to_string();
        }

        if (input_file.empty()) {
            std::error_code error;
            std::filesystem::remove(output / "input.wgcooked", error); // Left from an earlier run.
        }

        return is_runtime_valid && is_input_valid && write_file(output / "runtime.wgcooked", runtime_file)
               && (input_file.empty() || write_file(output / "input.wgcooked", input_file));
    }

} // namespace

/**
 * Converts a `.wgame` file to the cooked project of Shipping builds. With the folder of the executables, also converts
 * the frames and system lists of the project, the engine and its plugins, and the actions of the player.
 */
int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) {
        std::cerr << "usage: wmoge_project_cooker FILE OUTPUT_FOLDER [ENGINE_FOLDER]\n";
        return 2;
    }

    // Report the problems of all files.
    const std::filesystem::path output = argv[2];
    bool                        is_ok  = cook_project_file(argv[1], output / "project.wgcooked");
    if (argc == 4) {
        is_ok = cook_yaml_files(argv[1], argv[3], output) && is_ok;
    }

    return is_ok ? 0 : 1;
}
