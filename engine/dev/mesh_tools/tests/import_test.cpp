// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace wmoge::mesh_tools::test {
    namespace {

        /** @brief Runs the asset tool on a new project. */
        class MeshImportTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_folder = std::filesystem::temp_directory_path() / "wmoge_mesh_import_test";
                std::filesystem::remove_all(m_folder);
                std::filesystem::create_directories(m_folder / "project/sources");
                serialization_tools::Diagnostics diagnostics;
                ASSERT_TRUE(m_mesh_types.add_to(m_types, m_importers, m_processors, diagnostics))
                    << diagnostics.to_string();
            }

            void TearDown() override { std::filesystem::remove_all(m_folder); }

            void write(const std::string& path, const std::string& text) const {
                std::filesystem::create_directories((m_folder / "project" / path).parent_path());
                std::ofstream(m_folder / "project" / path, std::ios::binary) << text;
            }

            [[nodiscard]] std::string read(const std::string& path) const {
                std::ifstream file(m_folder / path, std::ios::binary);
                return {std::istreambuf_iterator<char>(file), {}};
            }

            [[nodiscard]] int run(std::vector<std::string> arguments) {
                arguments.insert(arguments.begin() + 1, (m_folder / "project").generic_string());
                std::ostringstream output;
                std::ostringstream errors;
                const int          result =
                    cooking::run_asset_tool(arguments, {m_types, m_importers, m_processors}, output, errors);
                m_errors = errors.str();
                return result;
            }

            std::filesystem::path          m_folder;
            MeshTypes                      m_mesh_types;
            asset_tools::AssetTypeRegistry m_types;
            asset_tools::ImporterRegistry  m_importers;
            cooking::ProcessorRegistry     m_processors;
            std::string                    m_errors;
        };

        TEST_F(MeshImportTest, ImportsAndPackagesAllObjects) {
            const std::string triangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
            write("sources/room.obj", triangle + "o Door_LOD0\nf 1 2 3\no Door_LOD1\nf 1 2 3\no Old-Table\nf 1 2 3\n");
            ASSERT_EQ(run({"import", "sources/room.obj"}), 0) << m_errors;
            EXPECT_TRUE(std::filesystem::exists(m_folder / "project/assets/door.wgmesh"));
            EXPECT_TRUE(std::filesystem::exists(m_folder / "project/assets/old_table.wgmesh"));

            write("assets/game.wgroots", "assets:\n  - { name: door, path: door.wgmesh }\n");
            const std::string first  = (m_folder / "first").generic_string();
            const std::string second = (m_folder / "second").generic_string();
            ASSERT_EQ(run({"package", "game.wgroots", first}), 0) << m_errors;
            std::filesystem::remove_all(m_folder / "project/.wmoge");
            ASSERT_EQ(run({"package", "game.wgroots", second}), 0) << m_errors;
            EXPECT_FALSE(read("first/game.wgpak").empty());
            EXPECT_EQ(read("first/game.wgpak"), read("second/game.wgpak"));
        }

        TEST_F(MeshImportTest, NamesDamagedSources) {
            write("sources/door.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\no door\nf 1 2 3\n");
            ASSERT_EQ(run({"import", "sources/door.obj"}), 0) << m_errors;
            write("assets/game.wgroots", "assets:\n  - { name: door, path: door.wgmesh }\n");
            write("sources/door.obj", "v 0 0 0\n");
            EXPECT_EQ(run({"cook", "game.wgroots"}), 1);
            EXPECT_NE(m_errors.find("sources/door.obj"), std::string::npos) << m_errors;

            write("sources/gate.obj", "");
            EXPECT_EQ(run({"import", "sources/gate.obj"}), 1);
            EXPECT_NE(m_errors.find("sources/gate.obj"), std::string::npos) << m_errors;
        }

    } // namespace
} // namespace wmoge::mesh_tools::test
