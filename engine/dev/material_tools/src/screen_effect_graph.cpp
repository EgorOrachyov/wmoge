// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/material_tools/material_graph.hpp>
#include <wmoge/material_tools/screen_effect_graph.hpp>

namespace wmoge::material_tools {

    namespace {

        [[nodiscard]] GraphDomain make_domain() {
            GraphDomain domain;
            domain.nodes = {
                {.name = "parameter", .code = "get_effect_parameter$n($s)", .slot = GraphSlotKind::Parameter},
                {.name   = "texture",
                 .code   = "sample_effect_texture($s, $0)",
                 .size   = 4,
                 .inputs = {{"uv", 2, "input.uv"}},
                 .slot   = GraphSlotKind::Texture},
                {.name   = "normal_map",
                 .code   = "unpack_effect_normal(sample_effect_texture($s, $0).xy)",
                 .size   = 3,
                 .inputs = {{"uv", 2, "input.uv"}},
                 .slot   = GraphSlotKind::NormalMap},
                {.name         = "image",
                 .code         = "sample_image($0)",
                 .size         = 3,
                 .inputs       = {{"uv", 2, "input.uv"}},
                 .sample_count = 1},
                {.name = "depth", .code = "get_screen_depth($0)", .size = 1, .inputs = {{"uv", 2, "input.uv"}}},
                {.name = "normal", .code = "get_screen_normal($0)", .size = 3, .inputs = {{"uv", 2, "input.uv"}}},
                {.name = "position", .code = "get_screen_position($0)", .size = 3, .inputs = {{"uv", 2, "input.uv"}}},
                {.name = "uv", .code = "input.uv", .size = 2},
                {.name = "aspect", .code = "input.aspect", .size = 1},
                {.name = "time", .code = "input.time", .size = 1},
            };

            // The number of samples is part of the type, so no value can make a shader slow.
            const auto add_blur =
                [&](StringView disk, StringView disk_code, StringView line, StringView line_code, u32 n) {
                    domain.nodes.push_back({
                        .name         = disk,
                        .code         = disk_code,
                        .size         = 3,
                        .inputs       = {{"uv", 2, "input.uv"}, {"radius", 1}},
                        .sample_count = n,
                    });
                    domain.nodes.push_back({
                        .name         = line,
                        .code         = line_code,
                        .size         = 3,
                        .inputs       = {{"uv", 2, "input.uv"}, {"offset", 2}},
                        .sample_count = n,
                    });
                };
            add_blur("blur_disk_8", "blur_disk(input, $0, $1, 8)", "blur_line_8", "blur_line($0, $1, 8)", 8);
            add_blur("blur_disk_16", "blur_disk(input, $0, $1, 16)", "blur_line_16", "blur_line($0, $1, 16)", 16);
            add_blur("blur_disk_32", "blur_disk(input, $0, $1, 32)", "blur_line_32", "blur_line($0, $1, 32)", 32);
            domain.outputs             = {{"color", 3, "color = $0;"}};
            domain.max_texture_samples = 128;
            return domain;
        }

    } // namespace

    const GraphDomain& get_screen_effect_domain() {
        static const GraphDomain s_domain = make_domain();
        return s_domain;
    }

    bool generate_screen_effect(
        const render::ScreenEffectSource& effect,
        serialization_tools::Diagnostics& diagnostics,
        std::string&                      out_code
    ) {
        const GraphSlots   slots    = get_slots(effect.parameters, effect.textures);
        const GraphDomain& domain   = get_screen_effect_domain();
        const bool         is_valid = check_slots(slots, domain, diagnostics);
        GraphCode          code;
        if (!compile_graph(effect.graph, slots, domain, diagnostics, code) || !is_valid) {
            return false;
        }

        out_code =
            "#pragma once\n\n#include \"screen_effect.hlsl\"\n\nfloat3 evaluate_screen_effect(ScreenInput input) {\n"
            "float3 color = sample_image(input.uv);\n"
            + code.statements + "return color;\n}\n";
        return true;
    }

} // namespace wmoge::material_tools
