// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "scene_test_utils.hpp"

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/scene_tools/scene_types.hpp>

#include <filesystem>
#include <memory>

namespace wmoge::scene_test {

    namespace {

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
                write("lobby.wgregion", make_file(SceneFileKind::Region, 10, R"(  nodes:
    - { id: 1, prefab: )" + id_text(2) + R"( }
    - { id: 2, components: { wmoge.scene_test.Mesh: { mesh: )" + id_text(20) + " } } }\n"));
                write_basement(5);
                write(
                    "hospital.wgscene",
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
                write("game.wgroots", "scenes: [ hospital.wgscene ]\n");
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
                    "basement.wgregion",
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
            SceneTypes                     m_scene_types{m_components};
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
            write("lobby.wgregion", make_file(SceneFileKind::Region, 10, R"(  nodes:
    - { id: 1, prefab: )" + id_text(2) + R"(, overrides: [ { node: [7], component: wmoge.scene_test.Door, set: {} } ] }
)"));
            std::string text = cook();
            EXPECT_NE(
                text.find("lobby.wgregion:6: nodes[0].overrides[0]: the prefab has no node [7]"),
                std::string::npos
            ) << text;
            write("guard.wgprefab", make_file(SceneFileKind::Prefab, 3, "  nodes: [ { id: 1, size: 5 } ]\n"));
            text = cook();
            EXPECT_NE(text.find("guard.wgprefab:5: error: nodes[0].size: unknown field"), std::string::npos) << text;

            // A file of another type cannot be used as a prefab.
            write_project();
            write(
                "lobby.wgregion",
                make_file(SceneFileKind::Region, 10, "  nodes: [ { id: 1, prefab: " + id_text(20) + " } ]\n")
            );
            EXPECT_NE(cook().find("20.wgmodel is not a prefab"), std::string::npos);
        }

        TEST_F(SceneCookingTest, ReportsReferencesOutOfARoamingObject) {
            write_project();
            write("guard.wgprefab", make_file(SceneFileKind::Prefab, 3, R"(  nodes:
    - { id: 1, persistent: Roaming, components: { wmoge.scene_test.Door: {} } }
)"));
            write("basement.wgregion", make_file(SceneFileKind::Region, 11, R"(  nodes:
    - { id: 1 }
    - { id: 2, prefab: )" + id_text(3) + R"(,
        overrides: [ { node: [1], component: wmoge.scene_test.Door, set: { panel: 1 } } ] }
)"));
            const std::string text = cook();
            EXPECT_NE(text.find("overrides[0].set.panel: the object refers to the node 1 outside"), std::string::npos)
                << text;
        }

    } // namespace

} // namespace wmoge::scene_test
