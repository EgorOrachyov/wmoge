// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/light_baking/gpu_light_baker.hpp>
#include <wmoge/material_tools/material_types.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>
#include <wmoge/render/light_probes.generated.hpp>
#include <wmoge/render/texture.generated.hpp>
#include <wmoge/render/texture_data.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace wmoge::light_baking::test {

    namespace {

        class CountingSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                if (message.level != LogLevel::Info) {
                    ++count;
                    std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
                }
            }

            u32 count = 0;
        };

        class TestHost final : public cooking::GpuHost {
        public:
            ~TestHost() override { m_lifecycle.shutdown(); }

            Status initialize() {
                static const MemoryDomainId domain = memory::register_domain({.name = "baking tests"}).value();
                EXPECT_TRUE(m_registry.initialize({}));
                rhi_vulkan::register_services(
                    m_registry,
                    {.memory_domain = domain, .needs_presentation = false, .enables_validation = true}
                );
                m_registry.require<rhi::Device>();
                EXPECT_TRUE(m_container.construct(m_registry));
                return m_lifecycle.initialize(m_registry, m_container);
            }

            [[nodiscard]] rhi::Device& get_device() noexcept override { return m_container.get<rhi::Device>(); }

        private:
            SystemAllocator      m_allocator;
            di::ServiceRegistry  m_registry{m_allocator};
            di::ServiceContainer m_container{m_allocator};
            di::ServiceLifecycle m_lifecycle{m_allocator};
        };

        constexpr const char* NO_GPU = "no suitable GPU";

        [[nodiscard]] std::unique_ptr<cooking::GpuHost> create_host(std::string& out_error) {
            auto host = std::make_unique<TestHost>();
            if (!host->initialize()) {
                out_error = NO_GPU;
                return nullptr;
            }

            return host;
        }

        /** @brief Return the text of an ID from a number with two digits. */
        [[nodiscard]] std::string make_id_text(u32 id) {
            return "00000000-0000-4000-8000-0000000000" + std::to_string(id);
        }

        [[nodiscard]] asset::AssetId make_id(u32 id) {
            Uuid uuid;
            uuid.bytes[6]  = 0x40;
            uuid.bytes[8]  = 0x80;
            uuid.bytes[15] = static_cast<u8>(id / 10 * 16 + id % 10);
            return asset::AssetId(uuid);
        }

        /** @brief Decoded probes of one volume. */
        struct Probes {
            std::array<u32, 3> counts{};
            std::vector<u8>    groups{};
            std::vector<f32>   values{};

            /** @brief Return the average light, or its change along an axis. */
            [[nodiscard]] Vec3 get(usize group, u32 x, u32 y, u32 z, usize coefficient = 0) const {
                const usize count = usize{counts[0]} * counts[1] * counts[2];
                const usize probe = (usize{z} * counts[1] + y) * counts[0] + x;
                Vec3        result;
                for (usize channel = 0; channel < 3; ++channel) {
                    result[channel] = values.at(((group * 3 + channel) * count + probe) * 4 + coefficient);
                }

                return result;
            }
        };

        [[nodiscard]] f32 from_half(u16 value) {
            const i32 exponent = (value >> 10) & 31;
            const f32 mantissa = static_cast<f32>(value & 1023) / 1024.0f;
            const f32 size     = exponent == 0 ? std::ldexp(mantissa, -14) : std::ldexp(1.0f + mantissa, exponent - 15);
            return (value & 0x8000) != 0 ? -size : size;
        }

        /** @brief Bakes closed rooms made of six squares each. */
        class BakingTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                m_folder = std::filesystem::temp_directory_path() / "wmoge_light_baking_test";
                std::filesystem::remove_all(m_folder);
                std::filesystem::create_directories(m_folder / "assets");
                ASSERT_TRUE(m_files.initialize({.max_files = 64}));
                ASSERT_TRUE(m_files.add_root(
                    {.name = "project", .folder = m_folder.generic_string(), .access = io::RootAccess::ReadWrite}
                ));
                ASSERT_TRUE(m_jobs.initialize(
                    {.worker_mode = jobs::WorkerMode::Shared, .frame_worker_count = 3u, .allow_blocking_io = true}
                ));
                serialization_tools::Diagnostics diagnostics;
                ASSERT_TRUE(m_components.add_engine_components(diagnostics));
                ASSERT_TRUE(m_scene_types.add_to(m_types, m_processors, diagnostics));
                ASSERT_TRUE(m_mesh_types.add_to(m_types, m_importers, m_processors, diagnostics));
                ASSERT_TRUE(m_texture_types.add_to(m_types, m_importers, m_processors, diagnostics));
                ASSERT_TRUE(m_material_types.add_to(m_types, m_processors, diagnostics)) << diagnostics.to_string();
                write_content();
            }

            void TearDown() override {
                m_gpu.reset();
                m_jobs.shutdown();
                m_files.shutdown();
                std::filesystem::remove_all(m_folder);
                log::flush();
                EXPECT_EQ(m_sink.count, 0u) << "The engine logged warnings or errors";
                log::shutdown();
            }

            void write(const std::string& name, const std::string& text) const {
                const std::filesystem::path path = m_folder / "assets" / name;
                std::filesystem::create_directories(path.parent_path());
                std::ofstream(path, std::ios::binary) << text;
            }

            [[nodiscard]] static std::string make_header(const std::string& type, u32 id) {
                return "type: " + type + "\nid: " + make_id_text(id) + "\nversion: 1\n";
            }

            /** @brief Write a square of one meter that faces along Z, and materials 20 to 23. */
            void write_content() const {
                write(
                    "square.obj",
                    "o square\nv -0.5 -0.5 0\nv 0.5 -0.5 0\nv 0.5 0.5 0\nv -0.5 0.5 0\n"
                    "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n"
                );
                write(
                    "square.wgmesh",
                    make_header("wmoge.render.Mesh", 10)
                        + "import:\n  importer: wmoge.mesh\n  source: assets/square.obj\n  part: square\n  settings: { "
                          "front: NegativeZ }\n"
                );
                write(
                    "base.wgmaterial",
                    make_header("wmoge.render.Material", 11)
                        + "data:\n  parameters:\n    - { name: tint, value: [0.5, 0.5, 0.5] }\n"
                          "    - { name: glow, value: [0, 0, 0] }\n  graph:\n    nodes:\n"
                          "      - { name: tint, type: parameter, slot: tint }\n"
                          "      - { name: glow, type: parameter, slot: glow }\n    outputs:\n"
                          "      - { name: base_color, source: tint }\n      - { name: emission, source: glow }\n"
                );
                write_instance("gray", 20, "[]");
                write_instance("red", 21, "[ { name: tint, value: [0.5, 0.02, 0.02] } ]");
                write_instance(
                    "lamp",
                    22,
                    "[ { name: tint, value: [0, 0, 0] }, { name: glow, value: [100, 200, 400] } ]"
                );
            }

            void write_instance(const std::string& name, u32 id, const std::string& parameters) const {
                write(
                    name + ".wgmatinst",
                    make_header("wmoge.render.MaterialInstance", id) + "data:\n  parent: " + make_id_text(11)
                        + "\n  parameters: " + parameters + "\n"
                );
            }

            void add_node(const std::string& transform, const std::string& components) {
                m_nodes += "    - { id: " + std::to_string(++m_node_count) + ", static: true, transform: { " + transform
                           + " }, components: { " + components + " } }\n";
            }

            /** @brief Add a square with a place relative to the middle of a room. */
            void add_square(
                f32                room,
                const std::string& place,
                const std::string& rotation,
                f32                size,
                u32                material,
                u32                group = 0
            ) {
                // Rooms lie side by side along X.
                const usize comma = place.find(',');
                const f32   x     = std::stof(place.substr(0, comma)) + room;
                add_node(
                    "translation: [" + std::to_string(x) + place.substr(comma) + "], rotation: [" + rotation
                        + "], scale: [" + std::to_string(size) + ", " + std::to_string(size) + ", 1]",
                    "wmoge.simulation.MeshRenderer: { mesh: " + make_id_text(10) + ", materials: [ "
                        + make_id_text(material) + " ], light_group: " + (group ? "g" + std::to_string(group) : "\"\"")
                        + " }"
                );
            }

            /** @brief Add a room of 4 m with its middle on the X axis. The wall toward negative X can be red. */
            void add_room(f32 x, u32 left_material = 20) {
                add_square(x, "0, 0, -2", "0, 0, 0, 1", 4, 20);
                add_square(x, "0, 0, 2", "0, 1, 0, 0", 4, 20);
                add_square(x, "-2, 0, 0", "0, 0.70710678, 0, 0.70710678", 4, left_material);
                add_square(x, "2, 0, 0", "0, -0.70710678, 0, 0.70710678", 4, 20);
                add_square(x, "0, -2, 0", "-0.70710678, 0, 0, 0.70710678", 4, 20);
                add_square(x, "0, 2, 0", "0.70710678, 0, 0, 0.70710678", 4, 20);
            }

            /** @brief Add a volume and return the ID of its probes. */
            [[nodiscard]] asset::AssetId add_volume(f32 x, f32 size, f32 spacing) {
                add_node(
                    "translation: [" + std::to_string(x) + ", 0, 0]",
                    "wmoge.simulation.ProbeVolume: { size: [" + std::to_string(size) + ", " + std::to_string(size)
                        + ", " + std::to_string(size) + "], spacing: " + std::to_string(spacing) + " }"
                );
                return cooking::make_derived_id(
                    make_id(30),
                    scene_tools::LIGHT_PROBES_KIND,
                    std::to_string(m_node_count)
                );
            }

            /** @brief Bake the scene and return all problems. */
            [[nodiscard]] std::string bake(cooking::GpuWorker* gpu) {
                write(
                    "scenes/house/scene.wgscene",
                    make_header("wmoge.world.Scene", 30) + "data:\n  light_groups: [g1, g2, g3]\n  nodes:\n" + m_nodes
                );
                asset_tools::ProblemList problems;
                const bool               is_ok = cooking::cook_content(
                    {.files         = m_files,
                     .jobs          = m_jobs,
                     .types         = m_types,
                     .importers     = m_importers,
                     .processors    = m_processors,
                     .content_roots = {"project"},
                     .target        = "test",
                     .gpu           = gpu,
                     .scenes        = {"house"}},
                    m_result,
                    problems
                );
                EXPECT_EQ(is_ok, problems.empty());
                std::string text;
                for (const serialization_tools::Diagnostics& diagnostics : problems) {
                    text += diagnostics.to_string();
                }

                return text;
            }

            /** @brief Read description and parts of a result. */
            [[nodiscard]] std::vector<std::vector<byte>> read(asset::AssetId id) {
                std::vector<std::vector<byte>> pieces;
                for (const ddc::CookedEntry& entry : m_result.assets.entries) {
                    if (entry.table.get_id() == id) {
                        EXPECT_TRUE(entry.table.read_pieces(m_files, entry.path, pieces));
                    }
                }

                EXPECT_EQ(pieces.size(), 2u);
                pieces.resize(2);
                return pieces;
            }

            [[nodiscard]] Probes read_probes(asset::AssetId id) {
                auto       pieces = read(id);
                const auto desc   = schema::open_block<render::LightProbesDesc>(pieces[0]);
                Probes     probes;
                if (!desc) {
                    ADD_FAILURE() << "The probes are damaged";
                    return probes;
                }

                probes.counts = desc.value()->counts;
                probes.groups.assign(desc.value()->groups.begin(), desc.value()->groups.end());
                std::vector<u16> values(pieces[1].size() / sizeof(u16));
                std::memcpy(values.data(), pieces[1].data(), pieces[1].size());
                for (const u16 value : values) {
                    probes.values.push_back(from_half(value));
                }

                const usize probe_count = usize{probes.counts[0]} * probes.counts[1] * probes.counts[2];
                EXPECT_EQ(probes.values.size(), probe_count * probes.groups.size() * 12);
                return probes;
            }

            /** @brief Tell whether the machine lacks a GPU, the compiled shaders or the shader compiler. */
            [[nodiscard]] static bool cannot_bake(const std::string& problems) {
                return problems.find(NO_GPU) != std::string::npos || problems.find("DXC") != std::string::npos
                       || problems.find("wmoge_shaders") != std::string::npos;
            }

            void ignore_log() {
                log::flush();
                m_sink.count = 0;
            }

            SystemAllocator                     m_allocator;
            CountingSink                        m_sink;
            std::filesystem::path               m_folder;
            io::FileSystem                      m_files;
            jobs::JobSystem                     m_jobs;
            GpuLightBaker                       m_baker{{
                .shader_folder    = WG_TEST_SHADER_FOLDER,
                .probe_paths      = 2048,
                .reflection_size  = 32,
                .reflection_paths = 128,
            }};
            scene_tools::ComponentRegistry      m_components;
            scene_tools::SceneTypes             m_scene_types{m_components, &m_baker};
            mesh_tools::MeshTypes               m_mesh_types;
            texture_tools::TextureTypes         m_texture_types;
            material_tools::MaterialTypes       m_material_types;
            asset_tools::AssetTypeRegistry      m_types;
            asset_tools::ImporterRegistry       m_importers;
            cooking::ProcessorRegistry          m_processors;
            cooking::ContentCookResult          m_result;
            std::unique_ptr<cooking::GpuWorker> m_gpu = std::make_unique<cooking::GpuWorker>(&create_host);
            std::string                         m_nodes;
            u32                                 m_node_count = 0;
        };

        constexpr const char* LAMP = "wmoge.simulation.Light: { color: [1, 1, 1, 1], intensity: 1000, range: 1000, "
                                     "light_group: g1";

        TEST_F(BakingTest, MatchesTheLightOfAClosedRoom) {
            add_room(0);
            add_node("translation: [0, 0, 0]", std::string(LAMP) + " }");
            const asset::AssetId id       = add_volume(0, 2, 1);
            const std::string    problems = bake(m_gpu.get());
            if (cannot_bake(problems)) {
                ignore_log();
                GTEST_SKIP() << problems;
            }

            ASSERT_EQ(problems, "");
            const Probes probes = read_probes(id);
            EXPECT_EQ(probes.counts, (std::array<u32, 3>{3, 3, 3}));
            ASSERT_EQ(probes.groups, (std::vector<u8>{1}));

            // Of all light that hits the walls of 96 m², half is reflected. The first reflection is brightest where the
            // lamp is near: seen from the middle, 1000 / (4 pi) cd give 11.92 lux on average. Later ones are even and
            // add up to as much light as the lamp emits. The light of the lamp itself is not part of the result.
            constexpr f32 PI       = 3.14159265f;
            const f32     expected = (11.92f + 1000.0f / 96.0f) * 0.5f / PI;
            const f32     middle   = probes.get(0, 1, 1, 1).x;
            std::printf(
                "[light] middle %.3f, expected %.3f nits\n",
                static_cast<f64>(middle),
                static_cast<f64>(expected)
            );
            EXPECT_NEAR(middle, expected, expected * 0.03f);

            // The room is symmetric.
            for (usize axis = 1; axis < 4; ++axis) {
                EXPECT_NEAR(probes.get(0, 1, 1, 1, axis).x, 0.0f, expected * 0.03f);
            }

            EXPECT_NEAR(probes.get(0, 0, 0, 0).x, probes.get(0, 2, 2, 2).x, expected * 0.03f);

            // Without a GPU, the result comes from the cache.
            ASSERT_EQ(bake(nullptr), "");
            EXPECT_EQ(m_result.assets.cooked_count, 0u);
        }

        TEST_F(BakingTest, SpreadsColorsAndKeepsLightInItsRoom) {
            // A wall of 20 cm separates the rooms. The second one has a glowing square and no lamp.
            add_room(0, 21);
            add_room(4.2f);
            add_node("translation: [0, 0, 0]", std::string(LAMP) + " }");
            add_square(4.2f, "0, 1.9, 0", "0.70710678, 0, 0, 0.70710678", 1, 22, 3);
            const asset::AssetId first    = add_volume(0, 4, 0.5f);
            const asset::AssetId second   = add_volume(4.2f, 4, 1);
            const std::string    problems = bake(m_gpu.get());
            if (cannot_bake(problems)) {
                ignore_log();
                GTEST_SKIP() << problems;
            }

            ASSERT_EQ(problems, "");
            const Probes red = read_probes(first);
            ASSERT_EQ(red.groups, (std::vector<u8>{1}));
            const Vec3 near = red.get(0, 1, 4, 4);
            const Vec3 far  = red.get(0, 7, 4, 4);
            std::printf(
                "[light] near %.2f %.2f, far %.2f %.2f\n",
                static_cast<f64>(near.x),
                static_cast<f64>(near.y),
                static_cast<f64>(far.x),
                static_cast<f64>(far.y)
            );
            EXPECT_GT(near.x / near.y, far.x / far.y * 1.1f);
            EXPECT_GT(far.x, far.y * 1.05f); // Red light reaches the other side.
            EXPECT_EQ(near.y, near.z);

            // Less green arrives from the red wall, so green grows along X.
            EXPECT_GT(red.get(0, 4, 4, 4, 1).y, red.get(0, 4, 4, 4, 1).x);

            const Probes glowing = read_probes(second);
            ASSERT_EQ(glowing.groups, (std::vector<u8>{3}));
            const Vec3 light = glowing.get(0, 2, 2, 2);
            EXPECT_GT(light.x, 0.5f);
            EXPECT_NEAR(light.y, light.x * 2.0f, light.x * 0.02f);
            EXPECT_NEAR(light.z, light.x * 4.0f, light.x * 0.08f); // Materials store blue less exactly.
            EXPECT_GT(glowing.get(0, 2, 2, 2, 2).y, 0.0f);         // It shines from above.
        }

        TEST_F(BakingTest, AddsDirectLightAndSky) {
            // Without a ceiling, the sky shines into the room.
            add_square(0, "0, -2, 0", "-0.70710678, 0, 0, 0.70710678", 4, 20);
            add_node(
                "translation: [0, 2, 0], rotation: [-0.70710678, 0, 0, 0.70710678]",
                "wmoge.simulation.Light: { type: Spot, color: [1, 1, 1, 1], intensity: 1000, range: 1000, "
                "inner_angle: 0.5, outer_angle: 0.6, light_group: g2, bake: Full }"
            );
            const asset::AssetId id       = add_volume(0, 2, 1);
            const std::string    problems = bake(m_gpu.get());
            if (cannot_bake(problems)) {
                ignore_log();
                GTEST_SKIP() << problems;
            }

            ASSERT_EQ(problems, "");
            const Probes probes = read_probes(id);
            ASSERT_EQ(probes.groups, (std::vector<u8>{2, 7}));

            // At a distance of 2 m the lamp gives 1000 / pi / 4 lux to the middle, but none to the corners.
            const f32 direct = 1000.0f / 3.14159265f / 4.0f;
            const f32 change = probes.get(0, 1, 1, 1, 2).x;
            std::printf(
                "[light] direct %.2f, expected about %.2f\n",
                static_cast<f64>(change),
                static_cast<f64>(2.0f * direct / (4.0f * 3.14159265f))
            );
            EXPECT_NEAR(change, 2.0f * direct / (4.0f * 3.14159265f), direct * 0.05f);
            EXPECT_LT(probes.get(0, 0, 1, 0).x, probes.get(0, 1, 1, 1).x * 0.5f);

            // More than half of all directions show the sky. The floor reflects a part of it.
            const Vec3 sky = probes.get(1, 1, 2, 1);
            EXPECT_GT(sky.x, 0.75f);
            EXPECT_LT(sky.x, 1.0f);
            EXPECT_GT(probes.get(1, 1, 0, 1, 2).x, 0.1f);
        }

        TEST_F(BakingTest, CapturesReflections) {
            add_room(0, 21);
            add_node("translation: [0, 0, 0]", std::string(LAMP) + " }");
            add_node("translation: [0, 0.5, 0]", "wmoge.simulation.ReflectionProbe: { size: [4, 4, 4] }");
            const asset::AssetId id =
                cooking::make_derived_id(make_id(30), scene_tools::REFLECTION_KIND, std::to_string(m_node_count));
            const std::string without_gpu = bake(nullptr);
            const std::string problems    = bake(m_gpu.get());
            if (cannot_bake(problems)) {
                ignore_log();
                GTEST_SKIP() << problems;
            }

            EXPECT_NE(without_gpu.find("needs a GPU"), std::string::npos);

            ASSERT_EQ(problems, "");
            auto       pieces = read(id);
            const auto desc   = schema::open_block<render::TextureDesc>(pieces[0]);
            ASSERT_TRUE(desc);
            EXPECT_TRUE(desc.value()->cube);
            EXPECT_EQ(desc.value()->width, 32u);
            EXPECT_EQ(desc.value()->layers, 6u);
            EXPECT_EQ(desc.value()->mips, 4u);
            EXPECT_EQ(desc.value()->format, render::TextureFormat::Bc6h);
            EXPECT_EQ(pieces[1].size(), render::get_mips_size(*desc.value(), 0, 4));

            // Behind a wall, there is nothing to reflect.
            add_node("translation: [0, 2.1, 0]", "wmoge.simulation.ReflectionProbe: { size: [4, 4, 4] }");
            add_square(0, "0, 2.2, 0", "-0.70710678, 0, 0, 0.70710678", 4, 20);
            EXPECT_NE(bake(m_gpu.get()).find("inside of an object"), std::string::npos);
        }

    } // namespace

} // namespace wmoge::light_baking::test
