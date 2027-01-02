// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#ifdef WG_TEST_ENGINE_FOLDER

    #include <wmoge/material_tools/screen_effect_graph.hpp>
    #include <wmoge/reflection/object_view.hpp>
    #include <wmoge/schema/schema.hpp>
    #include <wmoge/serialization_tools/cooking.hpp>
    #include <wmoge/shader_tools/template_compiler.hpp>

    #include <algorithm>
    #include <filesystem>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;

        /** @brief Return the compiler for all tests, which reads the engine shaders once. */
        [[nodiscard]] const shader_tools::TemplateCompiler& get_compiler(std::string& out_error) {
            static shader_tools::TemplateCompiler s_compiler;
            static const std::string              s_error = [] {
                const std::filesystem::path   folder(WG_TEST_ENGINE_FOLDER);
                shader_tools::TemplateOptions options{
                    .name                = "engine",
                    .generated           = folder / "generated",
                    .inputs              = {},
                    .include_directories = {folder / "shaders"},
                    .dxc                 = {},
                };
                for (const auto& entry : std::filesystem::directory_iterator(folder / "shaders")) {
                    if (entry.path().extension() == ".yaml") {
                        options.inputs.push_back(entry.path());
                    }
                }

                std::ranges::sort(options.inputs);
                return s_compiler.open(options);
            }();
            out_error = s_error;
            return s_compiler;
        }

        /** @brief Cooked effect, whose description must outlive the handle. */
        struct Effect {
            std::vector<byte>    description;
            Handle<ScreenEffect> handle;
        };

        class ScreenEffectsTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                m_renderer = create_renderer("deferred"_sid);
                add(create_mesh(make_cube()),
                    create_material({.shading = ShadingModel::Unlit}, {.base_color = {0.5f, 0.5f, 0.5f}}),
                    math::to_affine({.translation = {}, .scale = {3.0f, 3.0f, 2.0f}}));
            }

            void TearDown() override {
                if (m_system) {
                    EXPECT_TRUE(m_device->wait_idle());
                    for (const Effect& effect : m_effects) {
                        m_system->destroy_screen_effect(effect.handle);
                    }
                }

                ImageTest::TearDown();
            }

            [[nodiscard]] RendererHandle create_renderer(StringId implementation) {
                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                return m_system->create_renderer({.implementation = implementation, .target = target}).value();
            }

            /** @brief Compile a graph like the asset tools. Return null without a compiler. */
            [[nodiscard]] Handle<ScreenEffect> create_effect(ScreenEffectSource source) {
                serialization_tools::Diagnostics diagnostics;
                std::string                      code;
                EXPECT_TRUE(material_tools::generate_screen_effect(source, diagnostics, code))
                    << diagnostics.to_string();
                std::string       error;
                std::string       library;
                const auto&       compiler = get_compiler(error);
                const std::string problem =
                    error.empty()
                        ? compiler.compile("engine_screen_effect.hlsl", code, {{"screen_effect_cs", "effect"}}, library)
                        : error;
                if (problem.find("DXC") != std::string::npos) {
                    return {};
                }

                EXPECT_EQ(problem, "");
                std::vector<u64> aligned(library.size() / sizeof(u64) + 1);
                std::memcpy(aligned.data(), library.data(), library.size());
                Effect& effect = m_effects.emplace_back();
                EXPECT_TRUE(
                    serialization_tools::cook_object(
                        reflection::ObjectView(source),
                        {},
                        effect.description,
                        diagnostics
                    )
                );
                const auto desc  = schema::open_block<ScreenEffectDesc>(effect.description);
                const auto bytes = std::as_bytes(Span<const u64>(aligned)).first(library.size());
                effect.handle    = m_system->create_screen_effect(*desc.value(), bytes).value();
                return effect.handle;
            }

            /** @brief Return an effect that multiplies the image with its parameter `factor` and adds `offset`. */
            [[nodiscard]] static ScreenEffectSource make_grade(const Vec3& factor, const Vec3& offset) {
                ScreenEffectSource source;
                source.parameters = {
                    {"factor", {factor.x, factor.y, factor.z}},
                    {"offset", {offset.x, offset.y, offset.z}},
                };
                source.graph.nodes = {
                    {"factor", "parameter", "factor", {}},
                    {"offset", "parameter", "offset", {}},
                    {"image", "image", "", {}},
                    {"scaled", "multiply", "", {{"a", "image", {}}, {"b", "factor", {}}}},
                    {"sum", "add", "", {{"a", "scaled", {}}, {"b", "offset", {}}}},
                };
                source.graph.outputs = {{"color", "sum", {}}};
                return source;
            }

            [[nodiscard]] Image::Pixel render_center() { return render(m_renderer).get(CENTER, CENTER); }

            RendererHandle      m_renderer;
            std::vector<Effect> m_effects;
        };

        TEST_F(ScreenEffectsTest, ParametersChangeAtRuntime) {
            const Handle<ScreenEffect> effect = create_effect(make_grade({1.0f, 0.0f, 0.0f}, {}));
            if (!effect) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            const Image::Pixel plain    = render_center();
            ActiveScreenEffect active[] = {{.effect = effect}};
            m_screen_effects            = active;
            const Image::Pixel initial  = render_center();
            EXPECT_NEAR(initial.r, plain.r, 1);
            EXPECT_EQ(initial.g, 0);

            const EffectValue changed[] = {{.name = "factor"_sid, .value = {0.0f, 0.5f, 1.0f, 0.0f}}};
            active[0].parameters        = changed;
            const Image::Pixel result   = render_center();
            EXPECT_EQ(result.r, 0);
            EXPECT_NEAR(result.g, plain.g / 2, 1);
            EXPECT_NEAR(result.b, plain.b, 1);

            // The preview has no G-buffer, but the same effects.
            m_renderer               = create_renderer("preview"_sid);
            const Image::Pixel other = render_center();
            EXPECT_EQ(other.r, 0);
            EXPECT_NEAR(other.b, other.g * 2, 2);
        }

        TEST_F(ScreenEffectsTest, StrengthZeroAddsNoPass) {
            const Handle<ScreenEffect> effect = create_effect(make_grade({}, {1.0f, 1.0f, 1.0f}));
            if (!effect) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            static_cast<void>(render_center()); // The first graph also uploads the meshes.
            const Image::Pixel plain    = render_center();
            const u32          count    = m_graph->get_stats().pass_count;
            ActiveScreenEffect active[] = {{.effect = effect, .strength = 0.0f}};
            m_screen_effects            = active;
            EXPECT_EQ(render_center().r, plain.r);
            EXPECT_EQ(m_graph->get_stats().pass_count, count);
            active[0].strength = 0.5f;
            EXPECT_NEAR(render_center().r, (plain.r + 255) / 2, 1);
            EXPECT_EQ(m_graph->get_stats().pass_count, count + 1);
        }

        TEST_F(ScreenEffectsTest, HigherPriorityRunsLater) {
            const Handle<ScreenEffect> half  = create_effect(make_grade({0.5f, 0.5f, 0.5f}, {}));
            const Handle<ScreenEffect> white = create_effect(make_grade({}, {1.0f, 1.0f, 1.0f}));
            if (!half) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            ActiveScreenEffect active[] = {{.effect = white, .priority = 1}, {.effect = half, .priority = 2}};
            m_screen_effects            = active;
            EXPECT_NEAR(render_center().r, 128, 1);
            active[0].priority = 3;
            EXPECT_EQ(render_center().r, 255);
            active[0].priority = 2;
            EXPECT_NEAR(render_center().r, 128, 1) << "Equal ones keep their order";
        }

        TEST_F(ScreenEffectsTest, RunsBeforeToneMapping) {
            ScreenEffectSource         source = make_grade({2.0f, 2.0f, 2.0f}, {});
            const Handle<ScreenEffect> after  = create_effect(source);
            source.point                      = ScreenEffectPoint::BeforeToneMapping;
            const Handle<ScreenEffect> before = create_effect(source);
            if (!after) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            const Image::Pixel plain    = render_center();
            ActiveScreenEffect active[] = {{.effect = before}};
            m_screen_effects            = active;
            const Image::Pixel bright   = render_center();
            EXPECT_GT(bright.r, plain.r + 10) << "Twice the light";
            EXPECT_LT(bright.r, 250);
            active[0].effect = after;
            EXPECT_EQ(render_center().r, std::min(plain.r * 2, 255));
        }

        TEST_F(ScreenEffectsTest, ReadsSurfaces) {
            ScreenEffectSource source;
            source.graph.nodes = {
                {"depth", "depth", "", {}},
                {"far", "divide", "", {{"a", "depth", {}}, {"b", "", {8.0f}}}},
                {"normal", "normal", "", {}},
                {"position", "position", "", {}},
                {"result", "combine", "", {{"x", "far", {}}, {"y", "normal.z", {}}, {"z", "position.z", {}}}},
            };
            source.graph.outputs        = {{"color", "result", {}}};
            ActiveScreenEffect active[] = {{.effect = create_effect(source)}};
            if (!active[0].effect) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            // The front of the cube is two meters in front of the origin and the camera five.
            m_screen_effects          = active;
            const Image::Pixel result = render_center();
            EXPECT_NEAR(result.r, 96, 1);
            EXPECT_NEAR(result.g, 255, 1);
            EXPECT_NEAR(result.b, 255, 1);
        }

    } // namespace
} // namespace wmoge::render::test

#endif
