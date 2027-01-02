// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "test_images.hpp"

#include <wmoge/cooking/asset_tool.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace wmoge::texture_tools::test {
    namespace {

        /** @brief Runs the asset tool on a new project. */
        class TextureImportTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_folder = std::filesystem::temp_directory_path() / "wmoge_texture_import_test";
                std::filesystem::remove_all(m_folder);
                std::filesystem::create_directories(m_folder / "project/sources");
                serialization_tools::Diagnostics diagnostics;
                ASSERT_TRUE(m_texture_types.add_to(m_types, m_importers, m_processors, diagnostics))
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
            TextureTypes                   m_texture_types;
            asset_tools::AssetTypeRegistry m_types;
            asset_tools::ImporterRegistry  m_importers;
            cooking::ProcessorRegistry     m_processors;
            std::string                    m_errors;
        };

        TEST_F(TextureImportTest, ImportsAndPackages) {
            write("sources/icon.png", {std::begin(GRADIENT_PNG), std::end(GRADIENT_PNG)});
            ASSERT_EQ(run({"import", "sources/icon.png", "--folder", "ui"}), 0) << m_errors;
            write("assets/game.wgroots", "assets:\n  - { name: icon, path: ui/icon.wgtexture }\n");
            const std::string first  = (m_folder / "first").generic_string();
            const std::string second = (m_folder / "second").generic_string();
            ASSERT_EQ(run({"package", "game.wgroots", first}), 0) << m_errors;
            std::filesystem::remove_all(m_folder / "project/.wmoge");
            ASSERT_EQ(run({"package", "game.wgroots", second}), 0) << m_errors;
            EXPECT_FALSE(read("first/game.wgpak").empty());
            EXPECT_EQ(read("first/game.wgpak"), read("second/game.wgpak"));
        }

        TEST_F(TextureImportTest, NamesDamagedSources) {
            write("sources/icon.png", {std::begin(GRADIENT_PNG), std::end(GRADIENT_PNG)});
            ASSERT_EQ(run({"import", "sources/icon.png"}), 0) << m_errors;
            write("assets/game.wgroots", "assets:\n  - { name: icon, path: icon.wgtexture }\n");
            write("sources/icon.png", "no image");
            EXPECT_EQ(run({"cook", "game.wgroots"}), 1);
            EXPECT_NE(m_errors.find("sources/icon.png"), std::string::npos) << m_errors;
        }

    } // namespace
} // namespace wmoge::texture_tools::test
