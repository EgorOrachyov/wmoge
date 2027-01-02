// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/schema_tools/compiler.hpp>

#include <iostream>
#include <string>
#include <string_view>

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: wmoge_schema_compiler MODULE OUTPUT INPUT... [--import MODULE=SCHEMAS]...\n"
                     "    [--indirect MODULE=SCHEMAS]... [--export MACRO=HEADER] [--check]\n";
        return 2;
    }

    wmoge::schema_tools::Options options{argv[1], argv[2], {}};
    for (int i = 3; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--check") {
            options.check = true;
        } else if (option == "--import" || option == "--indirect" || option == "--export") {
            const std::string_view value     = i + 1 < argc ? argv[++i] : "";
            const auto             separator = value.find('=');
            if (separator == std::string_view::npos) {
                std::cerr << option << " expects NAME=VALUE\n";
                return 2;
            }

            const std::string name(value.substr(0, separator));
            const std::string target(value.substr(separator + 1));
            if (option == "--export") {
                options.export_macro  = name;
                options.export_header = target;
            } else {
                options.modules.push_back({name, target, option == "--import"});
            }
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
