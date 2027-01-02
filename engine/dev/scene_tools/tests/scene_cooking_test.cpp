// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_test_utils.hpp"

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/render/light_probes_source.generated.hpp>
#include <wmoge/render/material_source.generated.hpp>
#include <wmoge/render/mesh_source.generated.hpp>
#include <wmoge/render/texture_source.generated.hpp>
#include <wmoge/scene_tools/scene_types.hpp>

#include <filesystem>
#include <memory>
#include <mutex>

namespace wmoge::scene_test {

    namespace {

        /** @brief Remembers what it should bake and returns empty results. */
        class RecordingBaker final : public LightBaker {
        public:
            [[nodiscard]] u64 get_hash() const override { return m_hash; }

            [[nodiscard]] bool bake_probes(
                const LightBakeSceneSource& scene,
                const ProbeGrid&            grid,
                cooking::CookContext&       context
            ) const override {
                std::vector<std::vector<byte>> mesh;
                EXPECT_TRUE(context.read_asset(asset::AssetId(scene.objects.at(0).mesh.uuid()), mesh));
                const std::scoped_lock lock(m_mutex);
                m_scene = scene;
                m_grids.push_back(grid);
                render::LightProbesSource probes;
                return context.set_description(reflection::ObjectView(probes));
            }

            [[nodiscard]] bool bake_reflection(
                const LightBakeSceneSource&,
                const Vec3&           position,
                cooking::CookContext& context
            ) const override {
                const std::scoped_lock lock(m_mutex);
                m_positions.push_back(position);
                render::TextureSource texture;
                return context.set_description(reflection::ObjectView(texture));
            }

            u64                            m_hash = 1;
            mutable std::mutex             m_mutex;
            mutable LightBakeSceneSource   m_scene;
            mutable std::vector<ProbeGrid> m_grids;
            mutable std::vector<Vec3>      m_positions;
        };

        /** @brief Cooks a project with a scene of two regions. */
        class SceneCookingTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(m_files.initialize({.max_files = 64}));
                char       buffer[1'024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder.is_ok());
                m_folder = std::filesystem::path(std::u8string(folder.value().begin(), folder.value().end()))
                           / "wmoge_scene_tools_tests_data"
                           / ::testing::UnitTest::GetInstance()->current_test_info()->name();
                std::filesystem::remove_all(m_folder);
                const std::u8string native = m_folder.u8string();
                ASSERT_TRUE(m_files.add_root(
                    {.name              = "project",
                     .folder            = std::string(native.begin(), native.end()),
                     .access            = io::RootAccess::ReadWrite,
                     .create_if_missing = true}
                ));
                add_components(m_components);
                Diagnostics diagnostics;
                ASSERT_TRUE(m_components.add_engine_components(diagnostics));
                ASSERT_TRUE(m_types.add<render::MeshSource>("wgmesh", diagnostics));
                ASSERT_TRUE(m_types.add<render::MaterialSource>("wgmaterial", diagnostics));
                ASSERT_TRUE(m_types.add<render::MaterialInstanceSource>("wgmatinst", diagnostics));
                ASSERT_TRUE(m_scene_types.add_to(m_types, m_processors, diagnostics)) << diagnostics.to_string();
                ASSERT_TRUE(m_types.add<ModelSource>("wgmodel", diagnostics));
                jobs::JobSystemDesc workers;
                workers.worker_mode        = jobs::WorkerMode::Shared;
                workers.frame_worker_count = 3u;
                workers.allow_blocking_io  = true;
                ASSERT_TRUE(m_jobs.initialize(workers));
            }

            void TearDown() override {
                m_jobs.shutdown();
                m_files.shutdown();
                std::filesystem::remove_all(m_folder);
            }

            void write(const std::string& name, const std::string& text) {
                const Span<const char> data(text);
                ASSERT_TRUE(m_files.write_file("project:/assets/" + name, std::as_bytes(data)));
            }

            void write_model(u8 id) {
                write(
                    std::to_string(id) + ".wgmodel",
                    "type: wmoge.scene_test.Model\nid: " + id_text(id) + "\nversion: 1\ndata: { value: 1 }\n"
                );
            }

            /** @brief Write lamp 1, door 2, guard 3, regions 10 and 11, and the scene 12. */
            void write_project() {
                for (const u8 model : {u8{20}, u8{21}, u8{22}}) {
                    write_model(model);
                }

                write_lamp("bulb", 100);
                write("door.wgprefab", make_file(SceneFileKind::Prefab, 2, R"(  nodes:
    - { id: 1, persistent: Fixed, components: { wmoge.scene_test.Door: { light: 2 } } }
    - { id: 2, parent: 1, prefab: )" + id_text(1) + " }\n"));
                write(
                    "guard.wgprefab",
                    make_file(
                        SceneFileKind::Prefab,
                        3,
                        R"(  nodes:
    - { id: 1, persistent: Roaming, components: { wmoge.scene_test.Mesh: { mesh: )"
                            + id_text(21) + " } } }\n"
                    )
                );
                write("scenes/hospital/lobby.wgregion", make_file(SceneFileKind::Region, 10, R"(  nodes:
    - { id: 1, prefab: )" + id_text(2) + R"( }
    - { id: 2, components: { wmoge.scene_test.Mesh: { mesh: )" + id_text(20) + " } } }\n"));
                write_basement(5);
                write(
                    "scenes/hospital/scene.wgscene",
                    make_file(
                        SceneFileKind::Scene,
                        12,
                        R"(  regions:
    - { name: lobby, file: )"
                            + id_text(10) + R"(, load: Start }
    - { name: basement, file: )"
                            + id_text(11) + R"( }
  nodes:
    - { id: 1, components: { wmoge.scene_test.Trigger: { target: )"
                            + object_text(10, {1}) + R"( } } }
  on_demand:
    - { id: 5, prefab: )" + id_text(3)
                            + " }\n"
                    )
                );
                write("game.wgroots", "scenes: [ hospital ]\n");
            }

            void write_lamp(const std::string& name, u32 intensity) {
                write(
                    "lamp.wgprefab",
                    make_file(
                        SceneFileKind::Prefab,
                        1,
                        "  nodes: [ { id: 1, name: " + name + ", components: { wmoge.scene_test.Light: { intensity: "
                            + std::to_string(intensity) + " } } } ]\n"
                    )
                );
            }

            void write_basement(u32 index) {
                write(
                    "scenes/hospital/basement.wgregion",
                    make_file(
                        SceneFileKind::Region,
                        11,
                        R"(  nodes:
    - { id: 1, prefab: )" + id_text(3)
                            + R"( }
    - { id: 2, prefab: )" + id_text(3)
                            + R"(, transform: { translation: [)" + std::to_string(index) + R"(, 0, 0] },
        overrides: [ { node: [1], component: wmoge.scene_test.Mesh, set: { mesh: )"
                            + id_text(22) + " } } ] }\n"
                    )
                );
            }

            /** @brief Write a region 31 with a box, a lamp and probes in the scene 32, which contains a second box. */
            void write_lit_project(const std::string& box_position, const std::string& probes) {
                write("box.wgmesh", "type: wmoge.render.Mesh\nid: " + id_text(33) + "\nversion: 1\ndata: {}\n");
                write("red.wgmaterial", "type: wmoge.render.Material\nid: " + id_text(34) + "\nversion: 1\ndata: {}\n");
                write(
                    "red.wgmatinst",
                    "type: wmoge.render.MaterialInstance\nid: " + id_text(35)
                        + "\nversion: 1\ndata: { parent: " + id_text(34) + " }\n"
                );
                const std::string renderer =
                    "wmoge.simulation.MeshRenderer: { mesh: " + id_text(33) + ", materials: [ " + id_text(35) + " ] }";
                write(
                    "scenes/house/room.wgregion",
                    make_file(
                        SceneFileKind::Region,
                        31,
                        "  scene: " + id_text(32) + "\n  nodes:\n    - { id: 1, static: true, components: { " + renderer
                            + " } }\n    - { id: 2, components: { " + renderer
                            + " } }\n    - { id: 3, static: true, components: { wmoge.simulation.Light: "
                              "{ color: [1, 1, 1, 1], bake: Full, light_group: exits } } }\n    - { id: 4, "
                            + probes + " }\n"
                    )
                );
                write(
                    "scenes/house/scene.wgscene",
                    make_file(
                        SceneFileKind::Scene,
                        32,
                        "  light_groups: [ward, exits]\n  regions:\n    - { name: room, file: " + id_text(31)
                            + " }\n  nodes:\n    - { id: 1, name: box, static: true, transform: { translation: "
                            + box_position + " }, components: { " + renderer + " } }\n"
                    )
                );
                write("game.wgroots", "scenes: [ house ]\n");
            }

            /** @brief Cook the project. Return all problems as text. */
            std::string cook() {
                asset_tools::ProblemList problems;
                const bool               is_ok = cooking::cook_content(
                    {.files         = m_files,
                     .jobs          = m_jobs,
                     .types         = m_types,
                     .importers     = m_importers,
                     .processors    = m_processors,
                     .content_roots = {"project"},
                     .roots_file    = "game.wgroots",
                     .target        = "test"},
                    m_result,
                    problems
                );
                EXPECT_EQ(is_ok, problems.empty());
                std::string text;
                for (const Diagnostics& diagnostics : problems) {
                    text += diagnostics.to_string();
                }

                return text;
            }

            /** @brief Return the contents of all results by asset. */
            [[nodiscard]] std::map<asset::AssetId, Fingerprint> hash_results() {
                std::map<asset::AssetId, Fingerprint> hashes;
                for (const ddc::CookedEntry& entry : m_result.assets.entries) {
                    std::vector<byte> data;
                    EXPECT_TRUE(asset_tools::read_file(m_files, entry.path, data));
                    hashes.emplace(entry.table.get_id(), compute_fingerprint(data));
                }

                return hashes;
            }

            std::filesystem::path          m_folder;
            io::FileSystem                 m_files;
            jobs::JobSystem                m_jobs;
            ComponentRegistry              m_components;
            RecordingBaker                 m_baker;
            SceneTypes                     m_scene_types{m_components, &m_baker};
            asset_tools::AssetTypeRegistry m_types;
            asset_tools::ImporterRegistry  m_importers;
            cooking::ProcessorRegistry     m_processors;
            cooking::ContentCookResult     m_result;
        };

        TEST_F(SceneCookingTest, CooksAProjectDeterministically) {
            write_project();
            ASSERT_EQ(cook(), "");

            // Placed prefabs are part of their regions. Only the guard and its changed copy need an own asset.
            const auto hashes = hash_results();
            for (const asset::AssetId id :
                 {make_id(3),
                  make_id(10),
                  make_id(11),
                  make_id(12),
                  make_id(20),
                  make_id(21),
                  make_id(22),
                  make_instance_id(make_id(11), 2)}) {
                EXPECT_TRUE(hashes.contains(id)) << to_text(id);
            }

            EXPECT_EQ(hashes.size(), 8u);
            EXPECT_EQ(m_result.assets.cooked_count, 8u);
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 0u);
            std::filesystem::remove_all(m_folder / ".wmoge");
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 8u);
            EXPECT_EQ(hash_results(), hashes);
        }

        TEST_F(SceneCookingTest, CooksOnlyFilesThatContainAChange) {
            write_project();
            ASSERT_EQ(cook(), "");
            const auto before = hash_results();

            // The lamp is part of the lobby. The scene reads its regions to check their connections.
            write_lamp("bulb", 150);
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 2u);
            const auto after = hash_results();
            EXPECT_NE(after.at(make_id(10)), before.at(make_id(10)));
            for (const auto& [id, hash] : before) {
                EXPECT_TRUE(id == make_id(10) || after.at(id) == hash) << to_text(id);
            }

            // Names are only for people.
            write_lamp("light bulb", 150);
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 0u);

            // Moving the changed guard does not cook its prefab again.
            write_basement(6);
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 2u);
        }

        TEST_F(SceneCookingTest, ReportsProblemsWithTheirFile) {
            write_project();
            write("scenes/hospital/lobby.wgregion", make_file(SceneFileKind::Region, 10, R"(  nodes:
    - { id: 1, prefab: )" + id_text(2) + R"(, overrides: [ { node: [7], component: wmoge.scene_test.Door, set: {} } ] }
)"));
            std::string text = cook();
            EXPECT_NE(
                text.find("scenes/hospital/lobby.wgregion:6: nodes[0].overrides[0]: the prefab has no node [7]"),
                std::string::npos
            ) << text;
            write("guard.wgprefab", make_file(SceneFileKind::Prefab, 3, "  nodes: [ { id: 1, size: 5 } ]\n"));
            text = cook();
            EXPECT_NE(text.find("guard.wgprefab:5: error: nodes[0].size: unknown field"), std::string::npos) << text;

            // A file of another type cannot be used as a prefab.
            write_project();
            write(
                "scenes/hospital/lobby.wgregion",
                make_file(SceneFileKind::Region, 10, "  nodes: [ { id: 1, prefab: " + id_text(20) + " } ]\n")
            );
            EXPECT_NE(cook().find("20.wgmodel is not a prefab"), std::string::npos);
        }

        TEST_F(SceneCookingTest, ReportsReferencesOutOfARoamingObject) {
            write_project();
            write("guard.wgprefab", make_file(SceneFileKind::Prefab, 3, R"(  nodes:
    - { id: 1, persistent: Roaming, components: { wmoge.scene_test.Door: {} } }
)"));
            write("scenes/hospital/basement.wgregion", make_file(SceneFileKind::Region, 11, R"(  nodes:
    - { id: 1 }
    - { id: 2, prefab: )" + id_text(3) + R"(,
        overrides: [ { node: [1], component: wmoge.scene_test.Door, set: { panel: 1 } } ] }
)"));
            const std::string text = cook();
            EXPECT_NE(text.find("overrides[0].set.panel: the object refers to the node 1 outside"), std::string::npos)
                << text;
        }

        constexpr const char* PROBES =
            "static: true, transform: { translation: [1, 2, 3], rotation: [0, 0.70710678, 0, 0.70710678] }, "
            "components: { wmoge.simulation.ProbeVolume: { size: [4, 2.5, 0.5], spacing: 0.5 }, "
            "wmoge.simulation.ReflectionProbe: { size: [4, 3, 4] } }";

        TEST_F(SceneCookingTest, UnknownLightGroupsFail) {
            write_lit_project("[5, 0, 0]", PROBES);
            write(
                "scenes/house/scene.wgscene",
                make_file(
                    SceneFileKind::Scene,
                    32,
                    "  light_groups: [ward]\n  regions:\n    - { name: room, file: " + id_text(31) + " }\n"
                )
            );
            const std::string text = cook();
            EXPECT_NE(text.find("the scene has no light group 'exits'"), std::string::npos) << text;
            EXPECT_TRUE(m_baker.m_grids.empty());
        }

        TEST_F(SceneCookingTest, BakesTheStaticPartsOfTheWholeScene) {
            write_lit_project("[5, 0, 0]", PROBES);
            ASSERT_EQ(cook(), "");
            ASSERT_EQ(m_baker.m_grids.size(), 1u);
            ASSERT_EQ(m_baker.m_positions.size(), 1u);
            EXPECT_EQ(m_baker.m_positions[0], Vec3(1.0f, 2.0f, 3.0f));

            // The box without `static` is missing.
            const LightBakeSceneSource& scene = m_baker.m_scene;
            ASSERT_EQ(scene.objects.size(), 2u);
            EXPECT_EQ(scene.objects[0].transform.translation, Vec3(5.0f, 0.0f, 0.0f));
            EXPECT_EQ(scene.objects[0].materials.size(), 1u);
            ASSERT_EQ(scene.lights.size(), 1u);
            EXPECT_TRUE(scene.lights[0].is_full);
            EXPECT_EQ(scene.lights[0].light_group, 2u);

            const ProbeGrid& grid = m_baker.m_grids[0];
            EXPECT_EQ(grid.counts[0], 9u);
            EXPECT_EQ(grid.counts[1], 6u);
            EXPECT_EQ(grid.counts[2], 2u);
            EXPECT_NEAR(grid.rotation, 1.5707963f, 1e-4f);

            // The region loads the results together with its components.
            const asset::AssetId probes     = cooking::make_derived_id(make_id(31), LIGHT_PROBES_KIND, "4");
            const asset::AssetId reflection = cooking::make_derived_id(make_id(31), REFLECTION_KIND, "4");
            usize                found      = 0;
            for (const ddc::CookedEntry& entry : m_result.assets.entries) {
                if (entry.table.get_id() == make_id(31)) {
                    for (const ddc::CookedDependency& dependency : entry.table.get().dependencies) {
                        const asset::AssetId id(dependency.id);
                        found += (id == probes || id == reflection) && !dependency.on_demand ? 1 : 0;
                    }
                }
            }

            EXPECT_EQ(found, 2u);
        }

        TEST_F(SceneCookingTest, BakesVolumesOfTheSceneItself) {
            write_lit_project("[5, 0, 0]", PROBES);
            write(
                "scenes/house/scene.wgscene",
                make_file(
                    SceneFileKind::Scene,
                    32,
                    "  light_groups: [exits]\n  regions:\n    - { name: room, file: " + id_text(31)
                        + " }\n  nodes:\n    - { id: 9, " + std::string(PROBES) + " }\n"
                )
            );
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_baker.m_grids.size(), 2u);
            EXPECT_EQ(m_baker.m_scene.objects.size(), 1u); // That of the region.
            EXPECT_TRUE(hash_results().contains(cooking::make_derived_id(make_id(32), LIGHT_PROBES_KIND, "9")));
        }

        TEST_F(SceneCookingTest, BakesAgainOnlyAfterStaticChanges) {
            write_lit_project("[5, 0, 0]", PROBES);
            ASSERT_EQ(cook(), "");
            const auto before = hash_results();
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_result.assets.cooked_count, 0u);
            EXPECT_EQ(m_baker.m_grids.size(), 1u);

            // A box of the scene also changes the light in its region.
            write_lit_project("[6, 0, 0]", PROBES);
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_baker.m_grids.size(), 2u);
            EXPECT_EQ(m_baker.m_positions.size(), 2u);

            // The blend distance matters only at runtime.
            write_lit_project(
                "[6, 0, 0]",
                "static: true, transform: { translation: [1, 2, 3], rotation: [0, 0.70710678, 0, 0.70710678] }, "
                "components: { wmoge.simulation.ProbeVolume: { size: [4, 2.5, 0.5], spacing: 0.5, blend_distance: 1 }, "
                "wmoge.simulation.ReflectionProbe: { size: [4, 3, 4], priority: 3 } }"
            );
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_baker.m_grids.size(), 2u);

            // Another mesh has the same file but a new result.
            write(
                "box.wgmesh",
                "type: wmoge.render.Mesh\nid: " + id_text(33) + "\nversion: 1\ndata: { slots: [ wall ] }\n"
            );
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_baker.m_grids.size(), 3u);

            // So do other shaders of the baker.
            m_baker.m_hash = 2;
            ASSERT_EQ(cook(), "");
            EXPECT_EQ(m_baker.m_grids.size(), 4u);
        }

        TEST_F(SceneCookingTest, ReportsUnusableProbes) {
            write_lit_project("[5, 0, 0]", "components: { wmoge.simulation.ProbeVolume: { size: [4, 2, 4] } }");
            std::string text = cook();
            EXPECT_NE(text.find("baked light needs a static node"), std::string::npos) << text;
            write_lit_project(
                "[5, 0, 0]",
                "static: true, components: { wmoge.simulation.ProbeVolume: { size: [1, 0, 1] } }"
            );
            text = cook();
            EXPECT_NE(text.find("the volume needs a size"), std::string::npos) << text;
            write_lit_project(
                "[5, 0, 0]",
                "static: true, transform: { rotation: [0.6, 0, 0, 0.8] }, "
                "components: { wmoge.simulation.ProbeVolume: { size: [4, 2, 4] } }"
            );
            text = cook();
            EXPECT_NE(text.find("only be rotated around the vertical axis"), std::string::npos) << text;
            write_lit_project(
                "[5, 0, 0]",
                "static: true, components: { wmoge.simulation.ProbeVolume: { size: [100, 100, 100] } }"
            );
            text = cook();
            EXPECT_NE(text.find("more than 65536 probes"), std::string::npos) << text;
        }

        TEST_F(SceneCookingTest, ReportsMissingBakedLightWithoutABaker) {
            write_lit_project("[5, 0, 0]", PROBES);
            const SceneTypes               types(m_components);
            asset_tools::AssetTypeRegistry asset_types;
            cooking::ProcessorRegistry     processors;
            Diagnostics                    diagnostics;
            ASSERT_TRUE(types.add_to(asset_types, processors, diagnostics));
            std::swap(m_processors, processors);
            const std::string text = cook();
            std::swap(m_processors, processors);
            EXPECT_NE(text.find("the baked light is missing or outdated"), std::string::npos) << text;
        }

    } // namespace

} // namespace wmoge::scene_test
