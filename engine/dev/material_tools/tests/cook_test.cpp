// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/material_tools/material_types.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace wmoge::material_tools::test {
    namespace {

        /** @brief Runs the asset tool on a new project. */
        class MaterialCookTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_folder = std::filesystem::temp_directory_path() / "wmoge_material_cook_test";
                std::filesystem::remove_all(m_folder);
                std::filesystem::create_directories(m_folder / "project/assets");
                serialization_tools::Diagnostics diagnostics;
                ASSERT_TRUE(m_material_types.add_to(m_types, m_processors, diagnostics)) << diagnostics.to_string();
                write(
                    "assets/game.wgroots",
                    "assets:\n  - { name: red, path: red.wgmatinst }\n  - { name: blue, path: blue.wgmatinst }\n"
                );
                write_material("Opaque", "tint");
                write_instance("red", 2, "tint", "1, 0, 0");
                write_instance("blue", 3, "tint", "0, 0, 1");
            }

            void TearDown() override { std::filesystem::remove_all(m_folder); }

            void write(const std::string& path, const std::string& text) const {
                std::ofstream(m_folder / "project" / path, std::ios::binary) << text;
            }

            [[nodiscard]] static std::string make_header(const std::string& type, u32 id) {
                return "type: wmoge.render." + type + "\nid: 00000000-0000-4000-8000-00000000000" + std::to_string(id)
                       + "\nversion: 1\ndata:\n";
            }

            void write_material(const std::string& blend, const std::string& parameter) const {
                write(
                    "assets/base.wgmaterial",
                    make_header("Material", 1) + "  blend: " + blend
                        + "\n  parameters:\n    - { name: tint, value: [1, 1, 1] }\n  graph:\n    nodes:\n"
                          "      - { name: tint, type: parameter, slot: "
                        + parameter + " }\n    outputs:\n      - { name: base_color, source: tint }\n"
                );
            }

            void write_instance(
                const std::string& name,
                u32                id,
                const std::string& parameter,
                const std::string& value
            ) const {
                write(
                    "assets/" + name + ".wgmatinst",
                    make_header("MaterialInstance", id)
                        + "  parent: 00000000-0000-4000-8000-000000000001\n  parameters:\n    - { name: " + parameter
                        + ", value: [" + value + "] }\n"
                );
            }

            /** @brief Cook everything and return the problems. */
            [[nodiscard]] std::string cook() {
                std::ostringstream output;
                std::ostringstream errors;
                const std::string  arguments[] = {"cook", (m_folder / "project").generic_string(), "game.wgroots"};
                const int          result =
                    cooking::run_asset_tool(arguments, {m_types, m_importers, m_processors}, output, errors);
                EXPECT_EQ(result != 0, !errors.str().empty());
                m_output = output.str();
                return errors.str();
            }

            [[nodiscard]] static bool is_missing_compiler(const std::string& problems) {
                return problems.find("DXC") != std::string::npos;
            }

            std::filesystem::path          m_folder;
            MaterialTypes                  m_material_types;
            asset_tools::AssetTypeRegistry m_types;
            asset_tools::ImporterRegistry  m_importers;
            cooking::ProcessorRegistry     m_processors;
            std::string                    m_output;
        };

        void expect_contains(const std::string& text, const std::string& part) {
            EXPECT_NE(text.find(part), std::string::npos) << "No '" << part << "' in:\n" << text;
        }

        TEST_F(MaterialCookTest, CompilesShadersOnlyForChangedMaterials) {
            const std::string problems = cook();
            if (is_missing_compiler(problems)) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            ASSERT_EQ(problems, "");
            expect_contains(m_output, "3 assets cooked");
            ASSERT_EQ(cook(), "");
            expect_contains(m_output, "0 assets cooked");
            write_instance("red", 2, "tint", "1, 0.5, 0");
            ASSERT_EQ(cook(), "");
            expect_contains(m_output, "1 assets cooked");

            // Instances are checked again when their parent changes.
            write_material("Additive", "tint");
            ASSERT_EQ(cook(), "");
            expect_contains(m_output, "3 assets cooked");
        }

        TEST_F(MaterialCookTest, CompilesEveryNode) {
            struct Node {
                const char* type;
                const char* inputs; ///< All of them get three numbers.
            };

            constexpr Node NODES[] = {
                {"constant", "value"},
                {"add", "a b"},
                {"subtract", "a b"},
                {"multiply", "a b"},
                {"divide", "a b"},
                {"min", "a b"},
                {"max", "a b"},
                {"power", "a b"},
                {"step", "edge a"},
                {"abs", "a"},
                {"floor", "a"},
                {"ceil", "a"},
                {"fraction", "a"},
                {"square_root", "a"},
                {"sine", "a"},
                {"cosine", "a"},
                {"saturate", "a"},
                {"one_minus", "a"},
                {"negate", "a"},
                {"lerp", "a b t"},
                {"clamp", "a min max"},
                {"smooth_step", "min max a"},
                {"dot", "a b"},
                {"length", "a"},
                {"distance", "a b"},
                {"normalize", "a"},
                {"cross", "a b"},
                {"uv", ""},
                {"uv2", ""},
                {"vertex_color", ""},
                {"position", ""},
                {"normal", ""},
                {"time", ""},
                {"custom", ""},
                {"particle_color", ""},
                {"particle_age", ""},
            };
            std::string nodes   = "      - { name: p0, type: parameter, slot: one }\n"
                                  "      - { name: t0, type: texture, slot: color }\n"
                                  "      - { name: t1, type: normal_map, slot: bumps }\n"
                                  "      - { name: s0, type: add, inputs: [{ name: a, source: t0.rgb }, "
                                  "{ name: b, source: t1 }] }\n";
            u32         count   = 0;
            const auto  add_sum = [&](const std::string& name) {
                nodes += "      - { name: s" + std::to_string(count + 1) + ", type: add, inputs: [{ name: a, source: s"
                         + std::to_string(count) + " }, { name: b, source: " + name + ".x }] }\n";
                ++count;
            };
            add_sum("p0");
            for (const Node& node : NODES) {
                const std::string  name = "n_" + std::string(node.type);
                std::istringstream names(node.inputs);
                std::string        inputs;
                for (std::string input; names >> input;) {
                    inputs += "{ name: " + input + ", source: t1 }, ";
                }

                nodes += "      - { name: " + name + ", type: " + node.type + ", inputs: [" + inputs + "] }\n";
                add_sum(name);
            }

            for (const char* const shading : {"Lit", "Unlit"}) {
                for (const char* const blend : {"Opaque", "Transparent"}) {
                    write(
                        "assets/base.wgmaterial",
                        make_header("Material", 1) + "  blend: " + blend + "\n  shading: " + shading
                            + "\n  parameters:\n    - { name: one, value: [1] }\n    - { name: two, value: [1, 1] }\n"
                              "    - { name: tint, value: [1, 1, 1] }\n    - { name: four, value: [1, 1, 1, 1] }\n"
                              "  textures:\n    - { name: color }\n    - { name: bumps, use: Normal }\n"
                              "  graph:\n    nodes:\n"
                              "      - { name: p2, type: parameter, slot: two }\n"
                              "      - { name: p4, type: parameter, slot: four }\n"
                              "      - { name: c, type: combine, inputs: [{ name: x, source: p2.x }, "
                              "{ name: y, source: p4.w }] }\n"
                            + nodes + "    outputs:\n      - { name: base_color, source: s" + std::to_string(count)
                            + " }\n      - { name: normal, source: t1 }\n      - { name: custom, source: c }\n"
                              "      - { name: roughness, value: [0.5] }\n      - { name: metallic, value: [1] }\n"
                              "      - { name: specular, value: [1] }\n      - { name: occlusion, value: [1] }\n"
                              "      - { name: opacity, value: [1] }\n      - { name: emission, value: [1, 2, 3] }\n"
                    );
                    const std::string problems = cook();
                    if (is_missing_compiler(problems)) {
                        GTEST_SKIP() << "No DXC from the Vulkan SDK";
                    }

                    ASSERT_EQ(problems, "");
                }
            }
        }

        TEST_F(MaterialCookTest, CompilesEveryNodeOfScreenEffects) {
            write("assets/game.wgroots", "assets:\n  - { name: effect, path: effect.wgscreenfx }\n");
            constexpr const char* NODES[] = {
                "{ name: n0, type: parameter, slot: color }",
                "{ name: n1, type: texture, slot: dirt }",
                "{ name: n2, type: normal_map, slot: bumps }",
                "{ name: n3, type: image }",
                "{ name: n4, type: depth }",
                "{ name: n5, type: normal }",
                "{ name: n6, type: position }",
                "{ name: n7, type: uv }",
                "{ name: n8, type: aspect }",
                "{ name: n9, type: time }",
                "{ name: n10, type: blur_disk_8, inputs: [{ name: radius, value: [0.01] }] }",
                "{ name: n11, type: blur_disk_16, inputs: [{ name: radius, source: n4 }] }",
                "{ name: n12, type: blur_disk_32, inputs: [{ name: radius, value: [0.01] }] }",
                "{ name: n13, type: blur_line_8, inputs: [{ name: offset, value: [0.01, 0] }] }",
                "{ name: n14, type: blur_line_16, inputs: [{ name: offset, source: n7 }] }",
                "{ name: n15, type: blur_line_32, inputs: [{ name: offset, value: [0, 0.01] }] }",
            };
            std::string nodes = "      - { name: s0, type: constant, inputs: [{ name: value, value: [0, 0, 0] }] }\n";
            for (usize i = 0; i < std::size(NODES); ++i) {
                const std::string n = std::to_string(i);
                nodes += "      - " + std::string(NODES[i]) + "\n      - { name: s" + std::to_string(i + 1)
                         + ", type: add, inputs: [{ name: a, source: s" + n + " }, { name: b, source: n" + n
                         + ".x }] }\n";
            }

            write(
                "assets/effect.wgscreenfx",
                make_header("ScreenEffect", 4)
                    + "  point: BeforeToneMapping\n  parameters:\n    - { name: color, value: [1, 1, 1] }\n"
                      "  textures:\n    - { name: dirt }\n    - { name: bumps, use: Normal }\n"
                      "  graph:\n    nodes:\n"
                    + nodes + "    outputs:\n      - { name: color, source: s" + std::to_string(std::size(NODES))
                    + " }\n"
            );
            const std::string problems = cook();
            if (is_missing_compiler(problems)) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            ASSERT_EQ(problems, "");
            expect_contains(m_output, "1 assets cooked");
        }

        TEST_F(MaterialCookTest, NamesFileAndNodeOfProblems) {
            write_material("Opaque", "color");
            const std::string problems = cook();
            expect_contains(problems, "base.wgmaterial");
            expect_contains(problems, "node 'tint': the parameter 'color' does not exist");
        }

        TEST_F(MaterialCookTest, ChecksInstances) {
            write_instance("red", 2, "color", "1, 0, 0");
            write_instance("blue", 3, "tint", "1, 0");
            std::string problems = cook();
            if (is_missing_compiler(problems)) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            expect_contains(problems, "red.wgmatinst");
            expect_contains(problems, "the parent has no parameter 'color'");
            expect_contains(problems, "blue.wgmatinst");
            expect_contains(problems, "the parameter 'tint' has 3 numbers, not 2");
        }

    } // namespace
} // namespace wmoge::material_tools::test
