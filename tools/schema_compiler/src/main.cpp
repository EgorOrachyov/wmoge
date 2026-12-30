// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/schema_tools/compiler.hpp>

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: wmoge_schema_compiler MODULE OUTPUT INPUT... [--check]\n";
        return 2;
    }

    wmoge::schema_tools::Options options{argv[1], argv[2], {}};
    for (int i = 3; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--check") {
            options.check = true;
        } else {
            options.inputs.emplace_back(argv[i]);
        }
    }

    const auto error = wmoge::schema_tools::compile(options);
    if (!error.empty()) {
        std::cerr << error << '\n';
        return 1;
    }

    return 0;
}
