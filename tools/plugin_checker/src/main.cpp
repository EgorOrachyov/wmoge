// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/project/plugin_file.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {

    using Names = std::vector<std::string>;

    [[nodiscard]] std::string join(Names names) {
        std::string text;
        for (const std::string& name : names) {
            text += (text.empty() ? "" : ", ") + name;
        }

        return "[" + text + "]";
    }

    /** @brief Report a difference between both files. The order of names has no meaning. */
    [[nodiscard]] bool is_equal(const char* file, const char* field, Names expected, Names found) {
        std::ranges::sort(expected);
        std::ranges::sort(found);
        if (expected == found) {
            return true;
        }

        std::cerr << file << ": " << field << " is " << join(found) << ", but CMake states " << join(expected) << '\n';
        return false;
    }

} // namespace

/** Compares a `.wgplugin` file with the declaration of the plugin in CMake. */
int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: wmoge_plugin_checker FILE NAME DOMAIN [--modules NAME...] [--dependencies NAME...]\n";
        return 2;
    }

    Names  modules;
    Names  dependencies;
    Names* names = nullptr;
    for (int i = 4; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--modules") {
            names = &modules;
        } else if (argument == "--dependencies") {
            names = &dependencies;
        } else if (names) {
            names->emplace_back(argument);
        } else {
            std::cerr << "unexpected argument: " << argument << '\n';
            return 2;
        }
    }

    std::ifstream stream(argv[1], std::ios::binary);
    if (!stream) {
        std::cerr << argv[1] << ": cannot open the file\n";
        return 1;
    }

    const std::string                       text{std::istreambuf_iterator<char>(stream), {}};
    wmoge::project::PluginFileSource        plugin;
    wmoge::serialization_tools::Diagnostics diagnostics;
    if (!wmoge::project::parse_plugin_file(argv[1], text, plugin, diagnostics)) {
        std::cerr << diagnostics.to_string();
        return 1;
    }

    bool result = is_equal(argv[1], "name", {argv[2]}, {plugin.name});
    result &= is_equal(argv[1], "domain", {argv[3]}, {std::string(to_string(plugin.domain))});
    result &= is_equal(argv[1], "modules", modules, plugin.modules);
    result &= is_equal(argv[1], "dependencies", dependencies, plugin.dependencies);
    return result ? 0 : 1;
}
