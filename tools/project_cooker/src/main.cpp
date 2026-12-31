// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/io/file_system.hpp>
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

    [[nodiscard]] bool write_file(const char* path, const std::vector<byte>& file) {
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        output.close();
        if (!output) {
            std::cerr << path << ": cannot write the file\n";
        }

        return static_cast<bool>(output);
    }

    [[nodiscard]] bool cook_project_file(const char* input_path, const char* output_path) {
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

    [[nodiscard]] bool cook_runtime(const char* project_path, const char* engine_folder, const char* output_path) {
        std::filesystem::path folder = std::filesystem::path(project_path).parent_path();
        if (folder.empty()) {
            folder = ".";
        }

        io::FileSystem           files;
        std::vector<Diagnostics> problems;
        std::vector<byte>        file;
        if (!files.initialize({}) || !add_root(files, "project", folder) || !add_root(files, "engine", engine_folder)) {
            return false;
        }

        if (!project::cook_runtime_files(files, file, problems)) {
            for (const Diagnostics& problem : problems) {
                std::cerr << problem.to_string();
            }

            return false;
        }

        return write_file(output_path, file);
    }

} // namespace

/**
 * Converts a `.wgame` file to the cooked project of Shipping builds. With `--runtime`, also converts the frames and
 * system lists of the project, the engine and its plugins, which are found below the folder of the executables.
 */
int main(int argc, char** argv) {
    const bool has_runtime = argc == 6 && std::string_view(argv[3]) == "--runtime";
    if (argc != 3 && !has_runtime) {
        std::cerr << "usage: wmoge_project_cooker FILE OUTPUT [--runtime ENGINE_FOLDER OUTPUT]\n";
        return 2;
    }

    // Report the problems of both.
    bool is_ok = cook_project_file(argv[1], argv[2]);
    if (has_runtime) {
        is_ok = cook_runtime(argv[1], argv[4], argv[5]) && is_ok;
    }

    return is_ok ? 0 : 1;
}
