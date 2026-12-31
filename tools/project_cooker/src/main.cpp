// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/project/project_file.hpp>

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

/** Converts a `.wgame` file to the cooked project of Shipping builds. */
int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: wmoge_project_cooker FILE OUTPUT\n";
        return 2;
    }

    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        std::cerr << argv[1] << ": cannot open the file\n";
        return 1;
    }

    const std::string                       text{std::istreambuf_iterator<char>(input), {}};
    wmoge::app::ProjectDescSource           project;
    wmoge::serialization_tools::Diagnostics diagnostics;
    std::vector<wmoge::byte>                file;
    if (!wmoge::project::parse_project_file(argv[1], text, project, diagnostics)
        || !wmoge::project::cook_project(project, file, diagnostics)) {
        std::cerr << diagnostics.to_string();
        return 1;
    }

    std::ofstream output(argv[2], std::ios::binary);
    output.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    output.close();
    if (!output) {
        std::cerr << argv[2] << ": cannot write the file\n";
        return 1;
    }

    return 0;
}
