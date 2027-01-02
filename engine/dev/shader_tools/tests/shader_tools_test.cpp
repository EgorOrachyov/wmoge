// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/shader/shader_library.hpp>
#include <wmoge/shader_tools/compiler.hpp>
#include <wmoge/shader_tools/template_compiler.hpp>
#include <wmoge/shader_tools_test/shaders/sample.generated.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace wmoge::shader_tools::test {
    namespace {

        namespace fs = std::filesystem;

        /** @brief Folder with the fixtures that the build has generated code for. */
        const fs::path FIXTURES = WG_SHADER_FIXTURES;

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        /** @brief Runs the tool in a new folder per test. */
        class ShaderToolsTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                char       buffer[1024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder.is_ok());
                m_folder = fs::path(std::string(folder.value())) / "wmoge_shader_tools_tests_data"
                           / ::testing::UnitTest::GetInstance()->current_test_info()->name();
                fs::remove_all(m_folder);
                fs::create_directories(m_folder);
            }

            void TearDown() override {
                fs::remove_all(m_folder);
                log::shutdown();
            }

            void write(const std::string& name, const std::string& text) {
                std::ofstream(m_folder / name, std::ios::binary) << text;
            }

            [[nodiscard]] static std::string read(const fs::path& path) {
                std::ifstream file(path, std::ios::binary);
                return {std::istreambuf_iterator<char>(file), {}};
            }

            /** @brief Generate from inputs in the test folder and return the diagnostic. */
            std::string run_generate(const std::vector<std::string>& names, bool check = false) {
                return generate(
                    {.name = "test", .output = m_folder / "generated", .inputs = get_inputs(names), .check = check}
                );
            }

            /** @brief Diagnostic for a shader that consists of the given sections. */
            std::string run_sections(const std::string& sections) {
                write("a.yaml", "shader: a\n" + sections);
                return run_generate({"a.yaml"});
            }

            std::string run_build(const std::vector<std::string>& names, bool strip = false) {
                m_report = {};
                return build(
                    {
                        .name                = "test",
                        .generated           = m_folder / "generated",
                        .inputs              = get_inputs(names),
                        .include_directories = {FIXTURES / "../../../shaders"},
                        .output              = m_folder / "out.wgshaders",
                        .cache_directory     = m_folder / "cache",
                        .dxc                 = {},
                        .strip               = strip,
                    },
                    m_report
                );
            }

            /** @brief Without the Vulkan SDK only declarations and generation can be tested. */
            [[nodiscard]] bool has_compiler() {
                write("probe.yaml", "shader: probe\npasses:\n  main: { compute: main_cs }\n");
                write("probe.hlsl", "[numthreads(1, 1, 1)] void main_cs() {}\n");
                EXPECT_EQ(run_generate({"probe.yaml"}), "");
                const std::string error = run_build({"probe.yaml"});
                EXPECT_TRUE(error.empty() || error.find("DXC") != std::string::npos) << error;
                return error.empty();
            }

            [[nodiscard]] u32 count_compiled() const {
                u32 count = 0;
                for (const PassReport& pass : m_report.passes) {
                    count += pass.compiled;
                }

                return count;
            }

            [[nodiscard]] std::vector<fs::path> get_inputs(const std::vector<std::string>& names) const {
                std::vector<fs::path> inputs;
                for (const std::string& name : names) {
                    inputs.push_back(m_folder / name);
                }

                return inputs;
            }

            SystemAllocator m_allocator;
            SilentSink      m_sink;
            fs::path        m_folder;
            BuildReport     m_report;
        };

        void expect_contains(const std::string& text, const std::string& part) {
            EXPECT_NE(text.find(part), std::string::npos) << part << "\nin\n" << text;
        }

        TEST_F(ShaderToolsTest, ReportsMistakesWithFileAndLine) {
            const std::pair<const char*, const char*> cases[] = {
                {"unknown: 1\n", "a.yaml:2: error: unknown section"},
                {"structs:\n  P:\n    x: float5\n", "a.yaml:4: error: unknown type 'float5'"},
                {"structs:\n  P:\n    x: bool\n", "use uint"},
                {"structs:\n  P:\n    x: float[0]\n", "expected an array"},
                {"structs:\n  P:\n    class: float\n", "not a valid name"},
                {"structs:\n  P: { x: Q }\n  Q: { x: float }\n", "before their use"},
                {"structs:\n  P: { x: float4x4[3] }\nconstants: P\n", "need 192 bytes, but the limit is 128"},
                {"bindings:\n  set0:\n    x: Texture2D<float4>\n", "The device owns set 0"},
                {"bindings:\n  set1:\n    x: Texture9D<float4>\n", "a.yaml:4: error: unknown resource type"},
                {"bindings:\n  set1:\n    x: Texture2D<Foo>\n", "unknown element type"},
                {"bindings:\n  set1:\n    x: RWTexture2D<float4>\n", "needs a texel format"},
                {"bindings:\n  set1: { x: SamplerState }\n  set2: { x: SamplerState }\n", "already in use"},
                {"options:\n  A: [ONE]\n", "at least two values"},
                {"passes:\n  p: { vertex: v, compute: c }\n", "a.yaml:3: error: a pass needs"},
                {"passes:\n  p: { pixel: p }\n", "a pass needs"},
                {"passes:\n  p: { compute: c, state: { cull: none } }\n", "no render state"},
                {"passes:\n  p: { vertex: v, state: { cull: sideways } }\n", "cull"},
                {"passes:\n  p: { vertex: v, options: [A] }\n", "unknown option 'A'"},
                {"options:\n  A: bool\npasses:\n  p: { vertex: v, exclude: [{ A: true }] }\n", "does not use option"},
                {"include: [b.yaml]\n", "add the included file to the inputs"},
                {"structs: [\n", "a.yaml:"},
            };
            for (const auto& [sections, expected] : cases) {
                expect_contains(run_sections(sections), expected);
            }

            write("b.yaml", "shader: other\n");
            expect_contains(run_generate({"b.yaml"}), "b.yaml:1: error: 'shader' must be the name of the file");
        }

        TEST_F(ShaderToolsTest, LimitsVariants) {
            const std::string options = "options:\n  A: [A0, A1, A2, A3, A4, A5, A6, A7, A8]\n"
                                        "  B: [B0, B1, B2, B3, B4, B5, B6, B7, B8, B9, B10, B11, B12, B13, B14]\n"
                                        "passes:\n  p:\n    vertex: v\n    options: [A, B]\n";
            expect_contains(run_sections(options), "has 135 variants, but the limit is 128");
            EXPECT_EQ(run_sections(options + "    max_variants: 135\n"), "");
            EXPECT_EQ(run_sections(options + "    exclude: [{ A: A0 }]\n"), "");
        }

        TEST_F(ShaderToolsTest, SharesStructsThroughIncludes) {
            write("types.yaml", "shader: types\nstructs:\n  Light: { color: float3, range: float }\n");
            write(
                "a.yaml",
                "shader: a\ninclude: [types.yaml]\nbindings:\n  set1:\n    lights: StructuredBuffer<Light>\n"
            );
            EXPECT_EQ(run_generate({"a.yaml", "types.yaml"}), "");
            expect_contains(read(m_folder / "generated/shaders/a.generated.hlsl"), "#include \"types.generated.hlsl\"");

            write("types.yaml", "shader: types\ninclude: [a.yaml]\n");
            expect_contains(run_generate({"a.yaml", "types.yaml"}), "includes itself");
        }

        TEST_F(ShaderToolsTest, SharesSetsThroughIncludes) {
            write("scene.yaml", "shader: scene\nbindings:\n  set1:\n    values: ByteAddressBuffer\n");
            write("types.yaml", "shader: types\ninclude: [scene.yaml]\n");
            write(
                "a.yaml",
                "shader: a\ninclude: [scene.yaml, types.yaml]\nbindings:\n  set2:\n    image: Texture2D<float4>\n"
            );
            EXPECT_EQ(run_generate({"a.yaml", "scene.yaml", "types.yaml"}), "");

            const std::string hlsl = read(m_folder / "generated/shaders/a.generated.hlsl");
            EXPECT_EQ(hlsl.find("values"), std::string::npos);
            expect_contains(hlsl, "image");
            const std::string cpp = read(m_folder / "generated/include/wmoge/test/shaders/a.generated.hpp");
            EXPECT_EQ(cpp.find("struct Set1"), std::string::npos);
            expect_contains(cpp, "struct Set2");

            write("a.yaml", "shader: a\ninclude: [scene.yaml]\nbindings:\n  set1:\n    image: Texture2D<float4>\n");
            expect_contains(run_generate({"a.yaml", "scene.yaml", "types.yaml"}), "already declared by an included");

            write("other.yaml", "shader: other\nbindings:\n  set1:\n    numbers: ByteAddressBuffer\n");
            write("a.yaml", "shader: a\ninclude: [scene.yaml, other.yaml]\n");
            expect_contains(run_generate({"a.yaml", "scene.yaml", "types.yaml", "other.yaml"}), "only one included");

            write("other.yaml", "shader: other\nbindings:\n  set2:\n    numbers: ByteAddressBuffer\n");
            write("a.yaml", "shader: a\ninclude: [other.yaml]\n");
            expect_contains(run_generate({"a.yaml", "scene.yaml", "types.yaml", "other.yaml"}), "structs and set1");
        }

        TEST_F(ShaderToolsTest, ReportsOutdatedFiles) {
            EXPECT_EQ(run_sections("structs:\n  P: { x: float }\n"), "");
            EXPECT_EQ(run_generate({"a.yaml"}, true), "");
            const fs::path    header = m_folder / "generated/include/wmoge/test/shaders/a.generated.hpp";
            const std::string first  = read(header);
            EXPECT_EQ(run_generate({"a.yaml"}), "");
            EXPECT_EQ(read(header), first);

            write("a.yaml", "shader: a\nstructs:\n  P: { x: uint }\n");
            expect_contains(run_generate({"a.yaml"}, true), "outdated or missing");
            EXPECT_EQ(read(header), first);
            write("a.yaml", "shader: a\nstructs:\n  P: { x: float }\n");
            write("generated/shaders/old.generated.hlsl", "");
            expect_contains(run_generate({"a.yaml"}, true), "unexpected generated file");
        }

        TEST_F(ShaderToolsTest, GeneratesUsableCode) {
            namespace sample = shaders::sample;
            static_assert(sizeof(sample::Params) == 88);
            static_assert(sample::get_draw_variant({}) == 0);
            static_assert(sample::get_draw_variant({.fast_path = true, .curve = sample::Curve::AgxPunchy}) == 5);

            const sample::Set1 set{
                .color    = std::bit_cast<rhi::TextureViewHandle>(u64{0x1'0000'0001}),
                .lights   = {.buffer = std::bit_cast<rhi::BufferHandle>(u64{0x1'0000'0002}), .offset = 256, .size = 64},
                .filtered = std::bit_cast<rhi::SamplerHandle>(u64{0x1'0000'0003}),
            };
            const auto bindings = set.get_bindings();
            ASSERT_EQ(bindings.size(), 3);
            EXPECT_EQ(bindings[0].type, rhi::BindingType::SampledTexture);
            EXPECT_EQ(bindings[1].slot, 1);
            EXPECT_EQ(bindings[1].offset, 256);
            EXPECT_EQ(bindings[2].type, rhi::BindingType::Sampler);
        }

        /** @brief The committed fixture code is current, compiles, and its library matches the C++ header. */
        TEST_F(ShaderToolsTest, BuildsLibraryForGeneratedCode) {
            if (!has_compiler()) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            const BuildOptions options{
                .name                = "shader_tools_test",
                .generated           = FIXTURES / "generated",
                .inputs              = {FIXTURES / "shaders/sample.yaml", FIXTURES / "shaders/sample_types.yaml"},
                .include_directories = {FIXTURES / "../../../shaders"},
                .output              = m_folder / "sample.wgshaders",
                .cache_directory     = m_folder / "cache",
                .dxc                 = {},
                .strip               = true,
            };
            BuildReport report;
            ASSERT_EQ(build(options, report), "");
            const std::string file = read(options.output);
            ASSERT_EQ(build(options, report), "");
            EXPECT_EQ(read(options.output), file);

            std::vector<u64> words(file.size() / 8 + 1);
            std::memcpy(words.data(), file.data(), file.size());
            const auto library = shader::ShaderLibrary::open(std::as_bytes(Span<const u64>(words)).first(file.size()));
            ASSERT_TRUE(library.is_ok());

            namespace sample = shaders::sample;
            const auto draw  = library.value().find_pass(sample::DRAW_PASS);
            ASSERT_TRUE(draw.is_ok());
            const sample::Options excluded{.fast_path = true, .curve = sample::Curve::Aces};
            EXPECT_EQ(library.value().find_variant(*draw.value(), sample::get_draw_variant(excluded)), nullptr);
            const auto* const variant = library.value().find_variant(*draw.value(), sample::get_draw_variant({}));
            ASSERT_NE(variant, nullptr);

            const rhi::Format            format = rhi::Format::Rgba8Unorm;
            rhi::ColorTargetDesc         target;
            shader::GraphicsPipelineInfo info{.variant = variant, .state = "two_sided", .color_formats = {&format, 1}};
            const auto                   desc = library.value().make_pipeline_desc(info, {&target, 1});
            ASSERT_TRUE(desc.is_ok());
            EXPECT_EQ(desc.value().cull_mode, rhi::CullMode::None);
            EXPECT_TRUE(target.blend.is_enabled);

            const auto update = library.value().find_pass(sample::UPDATE_PASS);
            ASSERT_TRUE(update.is_ok());
            const auto* const compute = library.value().find_variant(*update.value());
            ASSERT_NE(compute, nullptr);
            const auto layout = library.value().get_shader_desc(*compute, rhi::ShaderStage::Compute).layout;
            EXPECT_EQ(layout.group_size[0], 8);
            EXPECT_EQ(layout.group_size[1], 4);
            EXPECT_EQ(layout.root_constant_size, sizeof(sample::Params));
        }

        TEST_F(ShaderToolsTest, CompilesOnlyChanges) {
            if (!has_compiler()) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            write("a.yaml", "shader: a\noptions:\n  A: bool\npasses:\n  p: { compute: main_cs, options: [A] }\n");
            write("a.hlsl", "#include \"value.hlsl\"\n[numthreads(1, 1, 1)] void main_cs() { uint x = VALUE + A; }\n");
            write("value.hlsl", "#define VALUE 1\n");
            ASSERT_EQ(run_generate({"a.yaml"}), "");
            ASSERT_EQ(run_build({"a.yaml"}), "");
            EXPECT_EQ(count_compiled(), 2);
            ASSERT_EQ(run_build({"a.yaml"}), "");
            EXPECT_EQ(count_compiled(), 0);
            write("value.hlsl", "#define VALUE 2\n");
            ASSERT_EQ(run_build({"a.yaml"}), "");
            EXPECT_EQ(count_compiled(), 2);

            for (const auto& entry : fs::directory_iterator(m_folder / "cache")) {
                std::ofstream(entry.path(), std::ios::binary) << "damaged cache entry";
            }
            ASSERT_EQ(run_build({"a.yaml"}), "");
            EXPECT_EQ(count_compiled(), 2);
            ASSERT_EQ(run_build({"a.yaml"}, true), "");
            const std::string library = read(m_folder / "out.wgshaders");
            EXPECT_EQ(library.find("VALUE"), std::string::npos);
        }

        TEST_F(ShaderToolsTest, ReplacesOneFileOfTemplate) {
            if (!has_compiler()) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            write("a.yaml", "shader: a\noptions:\n  A: bool\npasses:\n  p: { compute: main_cs, options: [A] }\n");
            write("a.hlsl", "#include \"code.hlsl\"\n[numthreads(1, 1, 1)] void main_cs() { uint x = get() + A; }\n");
            write("code.hlsl", "#error This file is always replaced\n");
            ASSERT_EQ(run_generate({"a.yaml"}), "");

            const TemplateOptions options{
                .name                = "test",
                .generated           = m_folder / "generated",
                .inputs              = get_inputs({"a.yaml"}),
                .include_directories = {},
                .dxc                 = {},
            };
            TemplateCompiler compiler;
            ASSERT_EQ(compiler.open(options), "");
            const u64   hash  = compiler.get_hash({"a"});
            const u64   other = compiler.get_hash({"b"});
            std::string file;
            ASSERT_EQ(compiler.compile("code.hlsl", "uint get() { return 1; }\n", {{"a", "p", 1}}, file), "");

            std::vector<u64> words(file.size() / 8 + 1);
            std::memcpy(words.data(), file.data(), file.size());
            const auto library = shader::ShaderLibrary::open(std::as_bytes(Span<const u64>(words)).first(file.size()));
            ASSERT_TRUE(library.is_ok());

            expect_contains(compiler.compile("code.hlsl", "uint get() { return y; }\n", {{"a", "p", 0}}, file), "'y'");
            expect_contains(compiler.compile("other.hlsl", "", {{"a", "p", 0}}, file), "does not include other.hlsl");
            expect_contains(compiler.compile("code.hlsl", "", {{"b", "p", 0}}, file), "unknown shader b");
            expect_contains(compiler.compile("code.hlsl", "", {{"a", "q", 0}}, file), "no such variant");
            expect_contains(compiler.compile("code.hlsl", "", {{"a", "p", 2}}, file), "no such variant");

            ASSERT_EQ(compiler.open(options), "");
            EXPECT_EQ(compiler.get_hash({"a"}), hash);
            write("a.hlsl", "#include \"code.hlsl\"\n[numthreads(2, 1, 1)] void main_cs() { uint x = get() + A; }\n");
            ASSERT_EQ(compiler.open(options), "");
            EXPECT_NE(compiler.get_hash({"a"}), hash);
            EXPECT_EQ(compiler.get_hash({"b"}), other) << "Only the named shaders count";
        }

        TEST_F(ShaderToolsTest, IncludesSharedFilesOnce) {
            if (!has_compiler()) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            write("types.yaml", "shader: types\nstructs:\n  P: { x: float }\n");
            write("a.yaml", "shader: a\ninclude: [types.yaml]\npasses:\n  p: { compute: main_cs }\n");
            ASSERT_EQ(run_generate({"a.yaml", "types.yaml"}), "");
            write("shared.hlsl", "#pragma once\n#include \"types.generated.hlsl\"\nfloat get(P p) { return p.x; }\n");
            write(
                "a.hlsl",
                "#include \"a.generated.hlsl\"\n#include \"shared.hlsl\"\n[numthreads(1, 1, 1)] void main_cs() {}\n"
            );
            EXPECT_EQ(run_build({"a.yaml", "types.yaml"}), "");
        }

        TEST_F(ShaderToolsTest, ReportsCompilerErrorsAtTheirSource) {
            if (!has_compiler()) {
                GTEST_SKIP() << "No DXC from the Vulkan SDK";
            }

            const std::string head = "[numthreads(1, 1, 1)] void main_cs() {";
            write("a.yaml", "shader: a\noptions:\n  A: bool\npasses:\n  p: { compute: main_cs }\n");
            ASSERT_EQ(run_generate({"a.yaml"}), "");
            const auto run = [&](const std::string& code) {
                write("a.hlsl", code);
                return run_build({"a.yaml"});
            };
            expect_contains(run(head + "\n    uint x = missing;\n}\n"), "a.hlsl:2:14: error: ");
            expect_contains(run(head + "}\n#if A\n#endif\n"), "a.hlsl:2:5: error: ");
            write("broken.hlsl", "\n\nfloat broken() { return other; }\n");
            expect_contains(run("#include \"broken.hlsl\"\n" + head + "}\n"), "broken.hlsl:3:25: error: ");
            expect_contains(run("#include \"nowhere.hlsl\"\n" + head + "}\n"), "a.hlsl:1:10: ");
            expect_contains(
                run("[[vk::binding(0, 1)]] RWByteAddressBuffer data;\n" + head + " data.Store(0, 1); }\n"),
                "'data' is not declared in a.yaml"
            );
            expect_contains(
                run("RWByteAddressBuffer data;\n" + head + " data.Store(0, 1); }\n"),
                "'data' is not declared in a.yaml"
            );
            EXPECT_FALSE(fs::exists(m_folder / "out.wgshaders") && count_compiled() == 0);
        }

        TEST_F(ShaderToolsTest, NamesTheRequiredCompiler) {
            write("a.yaml", "shader: a\npasses:\n  p: { compute: main_cs }\n");
            write("a.hlsl", "");
            ASSERT_EQ(run_generate({"a.yaml"}), "");
            BuildReport        report;
            const BuildOptions options{
                .name                = "test",
                .generated           = m_folder / "generated",
                .inputs              = {m_folder / "a.yaml"},
                .include_directories = {},
                .output              = m_folder / "out.wgshaders",
                .cache_directory     = {},
                .dxc                 = m_folder / "missing",
            };
            const std::string error = build(options, report);
            expect_contains(error, "missing");
            expect_contains(error, "DXC 1.7");
            EXPECT_FALSE(fs::exists(options.output));
        }

    } // namespace
} // namespace wmoge::shader_tools::test
