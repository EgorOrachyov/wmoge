// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/memory/system_allocator.hpp>
    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/core_services.hpp>
    #include <wmoge/di/service_container.hpp>
    #include <wmoge/di/service_lifecycle.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/platform/system_paths.hpp>
    #include <wmoge/plugin/plugin_context.hpp>
    #include <wmoge/plugin/plugin_manager.hpp>

    #include <gtest/gtest.h>

    #include <string>
    #include <vector>

namespace wmoge::plugin {

    namespace {

        /** @brief Start a program with the plugin, open its panel, change its value and return the export. */
        [[nodiscard]] std::string run(bool has_menu) {
            SystemAllocator   allocator;
            char              buffer[1'024];
            const std::string folder(platform::get_known_path(platform::KnownFolder::Executable, buffer).value());

            std::vector<std::string>     paths;
            std::vector<AvailablePlugin> available;
            paths.reserve(get_plugin_table().size()); // The plugins refer to the texts.
            for (AvailablePlugin plugin : get_plugin_table()) {
                if (!plugin.entry) {
                    plugin.path = paths.emplace_back(folder + "/" + std::string(plugin.path));
                }

                available.push_back(plugin);
            }

            PluginManager       manager(allocator);
            const StringView    selected[] = {"test_panel"};
            di::ServiceRegistry registry(allocator);
            EXPECT_TRUE(manager.load({.available = available, .selected = selected}));
            EXPECT_TRUE(registry.initialize({}));
            registry.bind<Allocator>().to_instance(allocator);
            if (has_menu) {
                debug_ui::register_services(registry);
                registry.require<debug_ui::DebugMenu>();
            }

            PluginContext context(registry);
            EXPECT_TRUE(manager.register_services(context));
            di::ServiceContainer container(allocator);
            EXPECT_TRUE(container.construct(registry));
            di::ServiceLifecycle lifecycle(allocator);
            EXPECT_TRUE(lifecycle.initialize(registry, container));
            if (!has_menu) {
                return "no menu";
            }

            using platform::Key;
            auto& menu = container.get<debug_ui::DebugMenu>();
            for (const Key key : {Key::F1, Key::Enter, Key::Enter, Key::Right}) {
                platform::Event event{};
                event.type = platform::EventType::KeyPressed;
                event.key  = {.key = key, .modifiers = {}};
                menu.process(event);
                menu.update(0.016f);
            }

            char text[128];
            return std::string(menu.format_changed_tweakables(text));
        }

        TEST(PanelPlugin, AddsPanelIfThereIsMenu) {
            EXPECT_EQ(run(true), "# ENEMY_COUNT = 5, was 4\n");
            EXPECT_EQ(run(false), "no menu");
        }

    } // namespace

} // namespace wmoge::plugin

#endif
