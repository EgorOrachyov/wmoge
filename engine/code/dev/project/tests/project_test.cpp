// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/project/plugin_file.hpp>
#include <wmoge/project/project_file.hpp>
#include <wmoge/project/project_loader.hpp>

#include <gtest/gtest.h>

namespace wmoge::project {

    namespace {

        using serialization_tools::Diagnostics;

        TEST(PluginFileTest, ReadsAllFields) {
            PluginFileSource plugin;
            Diagnostics      diagnostics;
            ASSERT_TRUE(parse_plugin_file(
                "inventory_dev.wgplugin",
                "type: wmoge.project.PluginFile\n"
                "version: 1\n"
                "data:\n"
                "  name: inventory_dev\n"
                "  version: 1.2.0\n"
                "  domain: Dev\n"
                "  platforms: [Windows, Linux]\n"
                "  dependencies: [inventory]\n"
                "  modules: [inventory_tools]\n"
                "  content_namespace: inventory\n",
                plugin,
                diagnostics
            )) << diagnostics.to_string();
            EXPECT_EQ(plugin.name, "inventory_dev");
            EXPECT_EQ(plugin.version, "1.2.0");
            EXPECT_EQ(to_string(plugin.domain), "dev");
            EXPECT_EQ(plugin.platforms, (std::vector{Platform::Windows, Platform::Linux}));
            EXPECT_EQ(plugin.dependencies, std::vector<std::string>{"inventory"});
            EXPECT_EQ(plugin.modules, std::vector<std::string>{"inventory_tools"});
            EXPECT_EQ(plugin.content_namespace, "inventory");
        }

        TEST(PluginFileTest, ReportsProblems) {
            const auto fails = [](const std::string& data) {
                PluginFileSource plugin;
                Diagnostics      diagnostics;
                EXPECT_FALSE(parse_plugin_file(
                    "a.wgplugin",
                    "type: wmoge.project.PluginFile\nversion: 1\n" + data,
                    plugin,
                    diagnostics
                ));
                return diagnostics.to_string();
            };
            EXPECT_NE(fails("data:\n  version: 1.0.0\n").find("name"), std::string::npos);
            EXPECT_NE(fails("data:\n  name: a\n  depends: [b]\n").find("a.wgplugin:5"), std::string::npos);
            EXPECT_FALSE(fails("data: [").empty());
        }

        const plugin::PluginDesc* get_linked_plugin() noexcept {
            return nullptr;
        }

        /** @brief Gives each test its own folder beside the executable for both roots. */
        class ProjectLoaderTest : public testing::Test {
        protected:
            void SetUp() override {
                char       buffer[1025];
                const auto executable = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(executable);
                const std::string folder = std::string(executable.value()) + "/wmoge_project_tests_data/"
                                           + testing::UnitTest::GetInstance()->current_test_info()->name();
                ASSERT_TRUE(m_files.initialize({}));
                for (const StringView name : {"engine", "project"}) {
                    ASSERT_TRUE(m_files.add_root({
                        .name              = name,
                        .folder            = folder + "/" + std::string(name),
                        .access            = io::RootAccess::ReadWrite,
                        .create_if_missing = true,
                    }));
                }

                // Files of an earlier run.
                static_cast<void>(m_files.remove_file("project:/second.wgame"));
            }

            void write(StringView path, StringView text) {
                ASSERT_TRUE(m_files.write_file(path, std::as_bytes(Span<const char>(text.data(), text.size()))));
            }

            void write_plugin(const std::string& domain, const std::string& name, const std::string& fields) {
                write(
                    "engine:/plugins/" + domain + "/" + name + ".wgplugin",
                    "type: wmoge.project.PluginFile\nversion: 1\ndata:\n  name: " + name + "\n" + fields
                );
            }

            io::FileSystem m_files;
        };

        constexpr StringView PROJECT = "type: wmoge.app.ProjectDesc\nversion: 1\ndata:\n"
                                       "  name: Night Shift\n  plugins: [second, linked]\n";

        TEST_F(ProjectLoaderTest, FindsPluginsOfThisPlatform) {
            write("project:/night_shift.wgame", PROJECT);
            write_plugin("runtime", "first", "");
            write_plugin("dev", "second", "  dependencies: [first]\n");
            write_plugin("runtime", "linked", "");
            write_plugin(
                "runtime",
                "foreign",
                WG_PLATFORM_WINDOWS ? "  platforms: [Linux]\n" : "  platforms: [Windows]\n"
            );
            write("engine:/plugins/runtime/broken.wgplugin", "data: [");

            const plugin::AvailablePlugin table[] = {
                {.name = "linked", .entry = &get_linked_plugin, .path = {}, .dependencies = {}},
                {.name = "first", .path = "ignored", .dependencies = {}},
            };
            YamlProjectLoader loader(table);
            const auto        project = loader.load(m_files);
            ASSERT_TRUE(project);
            EXPECT_EQ(project.value().name, "Night Shift");
            ASSERT_EQ(project.value().plugins.size(), 2u);
            EXPECT_EQ(project.value().plugins[0], "second");

            const auto available = project.value().available;
            ASSERT_EQ(available.size(), 3u);
            EXPECT_EQ(available[0].entry, &get_linked_plugin);
            EXPECT_EQ(available[1].name, "first");
            EXPECT_TRUE(available[1].path.starts_with("plugins/runtime/wmoge_plugin_first."));
            EXPECT_EQ(available[2].name, "second");
            EXPECT_TRUE(available[2].path.starts_with("plugins/dev/wmoge_plugin_second."));
            ASSERT_EQ(available[2].dependencies.size(), 1u);
            EXPECT_EQ(available[2].dependencies[0], "first");
        }

        TEST_F(ProjectLoaderTest, RequiresOneValidProjectFile) {
            static_cast<void>(m_files.remove_file("project:/first.wgame"));
            YamlProjectLoader loader;
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::NotFound);
            write("project:/first.wgame", "type: wmoge.app.ProjectDesc\nversion: 1\ndata:\n  plugins: []\n");
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::InvalidArgument);
            write("project:/first.wgame", PROJECT);
            EXPECT_TRUE(loader.load(m_files));
            write("project:/second.wgame", PROJECT);
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::InvalidArgument);
        }

        TEST_F(ProjectLoaderTest, ReadsTheCookedProject) {
            app::ProjectDescSource project;
            Diagnostics            diagnostics;
            std::vector<byte>      file;
            ASSERT_TRUE(parse_project_file("test.wgame", std::string(PROJECT), project, diagnostics));
            ASSERT_TRUE(cook_project(project, file, diagnostics)) << diagnostics.to_string();
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));

            app::CookedProjectLoader loader({});
            const auto               info = loader.load(m_files);
            ASSERT_TRUE(info);
            EXPECT_EQ(info.value().name, "Night Shift");
            ASSERT_EQ(info.value().plugins.size(), 2u);
            EXPECT_EQ(info.value().plugins[1], "linked");

            file.back() ^= byte{1};
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::CorruptData);
            file.resize(app::CookedProjectLoader::MAX_FILE_SIZE + 1);
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::OutOfCapacity);
            ASSERT_TRUE(m_files.remove_file(app::CookedProjectLoader::PATH));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::NotFound);
        }

    } // namespace

} // namespace wmoge::project
