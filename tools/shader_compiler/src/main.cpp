// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/shader_tools/compiler.hpp>

#include <cstdio>
#include <string_view>

namespace {

    using namespace wmoge;

    constexpr const char* USAGE = "usage: wmoge_shader_compiler generate NAME GENERATED INPUT... [--check]\n"
                                  "       wmoge_shader_compiler build NAME GENERATED INPUT... --output FILE\n"
                                  "           [--cache FOLDER] [--include FOLDER]... [--dxc PATH] [--strip]\n";

    /** @brief Options of both commands. */
    struct CommandLine {
        std::string                command;
        shader_tools::BuildOptions build;
        bool                       check = false;
    };

    [[nodiscard]] bool parse_arguments(int argc, char** argv, CommandLine& out_line) {
        if (argc < 5) {
            return false;
        }

        shader_tools::BuildOptions& build = out_line.build;
        out_line.command                  = argv[1];
        build.name                        = argv[2];
        build.generated                   = argv[3];
        for (int i = 4; i < argc; ++i) {
            const std::string_view argument = argv[i];
            const bool             has_next = i + 1 < argc;
            if (argument == "--check") {
                out_line.check = true;
            } else if (argument == "--strip") {
                build.strip = true;
            } else if (argument == "--output" && has_next) {
                build.output = argv[++i];
            } else if (argument == "--cache" && has_next) {
                build.cache_directory = argv[++i];
            } else if (argument == "--include" && has_next) {
                build.include_directories.emplace_back(argv[++i]);
            } else if (argument == "--dxc" && has_next) {
                build.dxc = argv[++i];
            } else if (argument.starts_with("--")) {
                return false;
            } else {
                build.inputs.emplace_back(argument);
            }
        }

        const bool is_generate = out_line.command == "generate" && build.output.empty();
        const bool is_build    = out_line.command == "build" && !build.output.empty() && !out_line.check;
        return !build.inputs.empty() && (is_generate || is_build);
    }

    [[nodiscard]] std::string run(const CommandLine& line) {
        const shader_tools::BuildOptions& build = line.build;
        if (line.command == "generate") {
            return shader_tools::generate(
                {.name = build.name, .output = build.generated, .inputs = build.inputs, .check = line.check}
            );
        }

        shader_tools::BuildReport report;
        std::string               error = shader_tools::build(build, report);
        for (const shader_tools::PassReport& pass : report.passes) {
            std::printf(
                "%s: %u variants, %u of %u stages compiled, %.2f s\n",
                pass.name.c_str(),
                pass.variant_count,
                pass.compiled,
                pass.stage_count,
                pass.seconds
            );
        }

        return error;
    }

} // namespace

int main(int argc, char** argv) {
    CommandLine line;
    if (!parse_arguments(argc, argv, line)) {
        std::fputs(USAGE, stderr);
        return 2;
    }

    const std::string error = run(line);
    if (!error.empty()) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }

    return 0;
}
