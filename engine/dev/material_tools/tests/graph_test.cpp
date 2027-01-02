// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/material_tools/material_graph.hpp>
#include <wmoge/material_tools/screen_effect_graph.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>

namespace wmoge::material_tools::test {
    namespace {

        using render::MaterialSource;
        using render::ScreenEffectSource;
        using render::ShaderGraphInputSource;
        using render::ShaderGraphNodeSource;
        using render::TextureUse;

        /** @brief Material with one parameter of each size and two textures. */
        [[nodiscard]] MaterialSource make_material() {
            MaterialSource material;
            material.parameters = {{"gloss", {0.5f}}, {"scale", {2.0f, 3.0f}}, {"tint", {1.0f, 1.0f, 1.0f}}};
            material.textures   = {{.name = "albedo"}, {.name = "bumps", .use = TextureUse::Normal}};
            return material;
        }

        struct Result {
            bool        is_valid = false;
            std::string code;
            std::string problems;
        };

        [[nodiscard]] Result generate(const MaterialSource& material) {
            Result                           result;
            serialization_tools::Diagnostics diagnostics;
            result.is_valid = generate_material(material, diagnostics, result.code);
            result.problems = diagnostics.to_string();
            EXPECT_EQ(result.is_valid, diagnostics.empty());
            return result;
        }

        void expect_contains(const std::string& text, const std::string& part) {
            EXPECT_NE(text.find(part), std::string::npos) << "No '" << part << "' in:\n" << text;
        }

        [[nodiscard]] ShaderGraphInputSource from(std::string name, std::string source) {
            return {.name = std::move(name), .source = std::move(source)};
        }

        [[nodiscard]] ShaderGraphInputSource value(std::string name, std::vector<f32> numbers) {
            return {.name = std::move(name), .source = {}, .value = std::move(numbers)};
        }

        TEST(MaterialGraphTest, GeneratesCodeInOrder) {
            MaterialSource material = make_material();
            material.graph.nodes    = {
                {"color", "multiply", "", {from("a", "base.rgb"), from("b", "tint")}},
                {"base", "texture", "albedo", {from("uv", "scaled_uv")}},
                {"scaled_uv", "multiply", "", {from("a", "uv"), from("b", "scale")}},
                {"uv", "uv", "", {}},
                {"scale", "parameter", "scale", {}},
                {"tint", "parameter", "tint", {}},
                {"gloss", "parameter", "gloss", {}},
                {"rough", "one_minus", "", {from("a", "gloss")}},
                {"bumps", "normal_map", "bumps", {value("strength", {2.0f})}},
            };
            material.graph.outputs = {
                from("base_color", "color"),
                from("roughness", "rough"),
                from("normal", "bumps"),
                value("emission", {0.25f}),
            };
            const Result result = generate(material);
            ASSERT_TRUE(result.is_valid) << result.problems;
            EXPECT_EQ(
                result.code,
                "#pragma once\n\n#include \"surface.hlsl\"\n\nSurface get_surface(SurfaceInput input) {\n"
                "Surface surface = make_surface(input);\n"
                "const float2 v0 = input.uv; // uv\n"
                "const float2 v1 = get_material_parameter2(input, 1); // scale\n"
                "const float2 v2 = v0 * v1; // scaled_uv\n"
                "const float4 v3 = sample_material_texture(input, 0, v2); // base\n"
                "const float3 v4 = get_material_parameter3(input, 3); // tint\n"
                "const float3 v5 = v3.rgb * v4; // color\n"
                "const float v6 = get_material_parameter(input, 0); // gloss\n"
                "const float v7 = 1.0 - v6; // rough\n"
                "const float3 v8 = apply_normal_map(input, sample_material_texture(input, 1, input.uv).xy, (2.0)); // "
                "bumps\n"
                "surface.base_color = saturate(v5);\n"
                "surface.roughness = saturate(v7);\n"
                "surface.normal = normalize(v8);\n"
                "surface.emission = max((float3)(0.25), 0.0);\n"
                "return surface;\n}\n"
            );
        }

        TEST(MaterialGraphTest, RemovesUnusedNodesButChecksThem) {
            MaterialSource material = make_material();
            material.graph.nodes    = {{"unused", "texture", "albedo", {}}, {"time", "time", "", {}}};
            material.graph.outputs  = {from("opacity", "time")};
            const Result result     = generate(material);
            ASSERT_TRUE(result.is_valid) << result.problems;
            EXPECT_EQ(result.code.find("unused"), std::string::npos);

            material.graph.nodes[0].slot = "missing";
            expect_contains(generate(material).problems, "node 'unused': the texture slot 'missing' does not exist");
        }

        TEST(MaterialGraphTest, RepeatsNumbersAndCombinesThem) {
            MaterialSource material = make_material();
            material.graph.nodes    = {
                {"wide", "combine", "", {value("x", {1.0f}), from("y", "clock"), value("z", {-0.5f})}},
                {"clock", "time", "", {}},
                {"mixed", "lerp", "", {from("a", "wide"), value("b", {0.0f}), from("t", "clock")}},
            };
            material.graph.outputs = {from("base_color", "mixed")};
            const Result result    = generate(material);
            ASSERT_TRUE(result.is_valid) << result.problems;
            expect_contains(result.code, "const float3 v1 = float3((1.0), v0, (-0.5)); // wide");
            expect_contains(result.code, "const float3 v2 = lerp(v1, (float3)(0.0), (float3)v0); // mixed");
        }

        TEST(MaterialGraphTest, NamesNodeOfEachProblem) {
            struct Case {
                std::vector<ShaderGraphNodeSource> nodes;
                std::string                        expected;
            };

            const ShaderGraphNodeSource uv{"uv", "uv", "", {}};
            const Case                  cases[] = {
                {{{"a", "blur", "", {}}}, "node 'a': the type 'blur' does not exist here"},
                {{{"a b", "uv", "", {}}}, "node 'a b': a name consists of letters, digits and underscores"},
                {{uv, uv}, "node 'uv': another node has the same name"},
                {{{"a", "abs", "", {}}}, "node 'a': input 'a' has no value"},
                {{{"a", "abs", "", {value("b", {1.0f})}}}, "node 'a': input 'b': no such input exists"},
                {{{"a", "abs", "", {value("a", {1.0f}), value("a", {1.0f})}}}, "input 'a': it is set twice"},
                {{{"a", "abs", "", {{.name = "a"}}}}, "input 'a': it needs either a source or a value"},
                {{{"a", "abs", "", {from("a", "b")}}}, "input 'a': the node 'b' does not exist"},
                {{uv, {"a", "abs", "", {from("a", "uv.z")}}}, "the channels 'z' do not fit a value with 2"},
                {{uv, {"a", "abs", "", {from("a", "uv.xg")}}}, "the channels 'xg' do not fit"},
                {{uv, {"a", "abs", "", {from("a", "uv.")}}}, "the channels '' do not fit"},
                {{{"a", "abs", "", {from("a", "b")}}, {"b", "abs", "", {from("a", "a")}}},
                 "node 'a': it depends on its own result"},
                {{uv, {"a", "add", "", {from("a", "uv"), value("b", {1.0f, 2.0f, 3.0f})}}},
                 "node 'a': the inputs have 2 and 3 channels"},
                {{{"a", "texture", "albedo", {value("uv", {1.0f, 2.0f, 3.0f})}}},
                 "input 'uv': it needs 2 channels but gets 3"},
                {{{"a", "texture", "bumps", {}}}, "node 'a': use the type 'normal_map' for normal maps"},
                {{{"a", "normal_map", "albedo", {}}}, "node 'a': the texture slot needs the use 'Normal'"},
                {{{"a", "parameter", "size", {}}}, "node 'a': the parameter 'size' does not exist"},
                {{{"a", "uv", "albedo", {}}}, "node 'a': this type has no slot"},
                {{{"a", "combine", "", {value("x", {1.0f}), value("y", {1.0f}), value("w", {1.0f})}}},
                 "node 'a': input 'w' needs a value for 'z'"},
                {{{"a", "abs", "", {value("a", {1, 2, 3, 4, 5})}}}, "a value has one to four finite numbers"},
                {{{"a", "abs", "", {value("a", {std::numeric_limits<f32>::infinity()})}}}, "finite numbers"},
            };
            for (const Case& entry : cases) {
                MaterialSource material = make_material();
                material.graph.nodes    = entry.nodes;
                const Result result     = generate(material);
                EXPECT_FALSE(result.is_valid) << entry.expected;
                expect_contains(result.problems, entry.expected);
            }
        }

        TEST(MaterialGraphTest, ReportsProblemOnlyAtItsSource) {
            MaterialSource material = make_material();
            material.graph.nodes    = {
                {"bad", "blur", "", {}},
                {"a", "abs", "", {from("a", "bad")}},
                {"b", "add", "", {from("a", "a"), from("b", "bad")}},
            };
            material.graph.outputs = {from("base_color", "b")};
            const Result result    = generate(material);
            EXPECT_EQ(std::count(result.problems.begin(), result.problems.end(), '\n'), 1) << result.problems;
        }

        TEST(MaterialGraphTest, ChecksOutputs) {
            MaterialSource material = make_material();
            material.graph.outputs  = {
                value("color", {1.0f}),
                value("roughness", {1.0f}),
                value("roughness", {1.0f}),
                value("normal", {1.0f, 2.0f}),
            };
            const std::string problems = generate(material).problems;
            expect_contains(problems, "output 'color': no such output exists");
            expect_contains(problems, "output 'roughness': it is set twice");
            expect_contains(problems, "output 'normal': it needs 3 channels but gets 2");
        }

        TEST(MaterialGraphTest, EnforcesLimits) {
            MaterialSource material;
            for (u32 i = 0; i < 16; ++i) {
                material.parameters.push_back({"p" + std::to_string(i), {1.0f, 1.0f, 1.0f, 1.0f}});
                material.textures.push_back({.name = "t" + std::to_string(i)});
            }

            std::string problems = generate(material).problems;
            expect_contains(problems, "all parameters together can have at most 62 numbers, not 64");
            expect_contains(problems, "there can be at most 15 texture slots");
            material.parameters.back().value.resize(2);
            material.textures.pop_back();
            EXPECT_TRUE(generate(material).is_valid);

            material.parameters[1].name  = "p0";
            material.parameters[2].value = {};
            problems                     = generate(material).problems;
            expect_contains(problems, "the name 'p0' is used twice");
            expect_contains(problems, "a parameter has one to four numbers");

            // A long chain is fine until there are too many samples, then too many nodes.
            material = make_material();
            material.graph.nodes.push_back({"n0", "texture", "albedo", {}});
            for (u32 i = 1; i < 32; ++i) {
                material.graph.nodes.push_back(
                    {"n" + std::to_string(i), "texture", "albedo", {from("uv", "n" + std::to_string(i - 1) + ".xy")}}
                );
            }
            material.graph.outputs = {from("base_color", "n31.rgb")};
            EXPECT_TRUE(generate(material).is_valid);
            material.graph.nodes.push_back({"n32", "texture", "albedo", {from("uv", "n31.xy")}});
            EXPECT_TRUE(generate(material).is_valid) << "Only used samples count";
            material.graph.outputs = {from("base_color", "n32.rgb")};
            expect_contains(generate(material).problems, "a graph can read textures at most 32 times");

            while (material.graph.nodes.size() <= 256) {
                material.graph.nodes.push_back({"m" + std::to_string(material.graph.nodes.size()), "time", "", {}});
            }
            expect_contains(generate(material).problems, "a graph can have at most 256 nodes");
        }

        TEST(MaterialGraphTest, NeedsTextureForCutout) {
            MaterialSource material = make_material();
            material.blend          = render::BlendMode::Cutout;
            expect_contains(generate(material).problems, "needs a cutout texture");
        }

        TEST(ScreenEffectGraphTest, LimitsSamples) {
            ScreenEffectSource effect;
            effect.graph.outputs.push_back({.name = "color", .source = "blur3", .value = {}});
            const auto add_blur = [&](const std::string& name, const std::string& source) {
                effect.graph.nodes.push_back({
                    .name   = name,
                    .type   = "blur_disk_32",
                    .slot   = "",
                    .inputs = {
                        {.name = "uv", .source = source, .value = {}},
                        {.name = "radius", .source = "", .value = {0.5f}}
                    },
                });
            };
            effect.graph.nodes.push_back({.name = "uv", .type = "uv", .slot = "", .inputs = {}});
            for (u32 i = 0; i < 4; ++i) {
                add_blur("blur" + std::to_string(i), i == 0 ? "uv" : "blur" + std::to_string(i - 1) + ".xy");
            }

            std::string                      code;
            serialization_tools::Diagnostics diagnostics;
            ASSERT_TRUE(generate_screen_effect(effect, diagnostics, code)) << diagnostics.to_string();
            EXPECT_NE(code.find(", (0.5), 32)"), std::string::npos) << code;
            EXPECT_NE(code.find("float3 evaluate_screen_effect(ScreenInput input) {"), std::string::npos);
            add_blur("blur4", "blur3.xy");
            effect.graph.outputs[0].source = "blur4";
            EXPECT_FALSE(generate_screen_effect(effect, diagnostics, code));
            EXPECT_NE(diagnostics.to_string().find("128"), std::string::npos) << diagnostics.to_string();
        }

        TEST(MaterialInstanceTest, ChecksOverrides) {
            const MaterialSource             parent = make_material();
            render::MaterialInstanceSource   instance;
            serialization_tools::Diagnostics diagnostics;
            instance.parameters = {{"gloss", {1.0f}}, {"tint", {1.0f, 0.0f, 0.0f}}};
            instance.textures   = {{.name = "albedo"}};
            EXPECT_TRUE(check_instance(instance, parent, diagnostics)) << diagnostics.to_string();

            instance.parameters     = {{"gloss", {1.0f, 2.0f}}, {"size", {1.0f}}, {"gloss", {1.0f}}};
            instance.textures       = {{.name = "mask"}};
            instance.cutout_texture = schema::AssetRefSource<render::Texture>(Uuid{.bytes = {1}});
            EXPECT_FALSE(check_instance(instance, parent, diagnostics));
            const std::string problems = diagnostics.to_string();
            expect_contains(problems, "the parameter 'gloss' has 1 numbers, not 2");
            expect_contains(problems, "the parent has no parameter 'size'");
            expect_contains(problems, "the parameter 'gloss' is changed twice");
            expect_contains(problems, "the parent has no texture slot 'mask'");
            expect_contains(problems, "the parent does not have the blend mode 'Cutout'");
        }

    } // namespace
} // namespace wmoge::material_tools::test
