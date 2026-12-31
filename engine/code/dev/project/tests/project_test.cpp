// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/project/plugin_file.hpp>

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

    } // namespace

} // namespace wmoge::project
