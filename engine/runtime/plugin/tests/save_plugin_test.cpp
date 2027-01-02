// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_manager.hpp>
#include <wmoge/save/save_settings.generated.hpp>
#include <wmoge/save/save_system.hpp>

#include <gtest/gtest.h>

#include <string>
#include <thread>
#include <vector>

#include "io_test_utils.hpp"

namespace wmoge {

    /** @brief Contract of the test plugin. The test only shares its name. */
    struct QuestStage {
        u32 value = 0;
    };

    template<>
    struct di::ServiceTraits<QuestStage> {
        static constexpr StringView NAME = "test_save.quest_stage";
    };

} // namespace wmoge

namespace wmoge::plugin {

    namespace {

        class SavePluginTest : public io::test::IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                static_cast<void>(m_files.remove_file("user:/saves/slot_1.wgsave"));
                ASSERT_TRUE(schema::register_save(m_types));
                m_types.freeze();
                m_paths.reserve(get_plugin_table().size()); // The plugins refer to the texts.
                for (AvailablePlugin plugin : get_plugin_table()) {
                    if (!plugin.entry) {
                        const std::string path(plugin.path);
                        plugin.path = m_paths.emplace_back(get_program_folder() + "/" + path);
                    }

                    m_available.push_back(plugin);
                }
            }

            /** @brief Run a program that uses the plugin until the action is complete. */
            template<typename Action>
            void run(QuestStage& stage, Action&& action) {
                PluginManager       manager(m_allocator);
                const StringView    selected[] = {"test_save"};
                config::Settings    settings(m_allocator);
                di::ServiceRegistry registry(m_allocator);
                ASSERT_TRUE(manager.load({.available = m_available, .selected = selected}));
                ASSERT_TRUE(settings.initialize(m_types));
                ASSERT_TRUE(registry.initialize({}));
                PluginContext context(registry);
                context.offer(stage);
                registry.bind<Allocator>().to_instance(m_allocator);
                registry.bind<jobs::JobRegistry>().to_self().with<Allocator>().lifecycle(jobs::JobRegistryDesc{});
                io::register_services(registry, m_files, {.thread_count = 2, .max_requests = 8});
                jobs::register_services(registry, {.frame_worker_count = 1u, .background_worker_count = 1u});
                config::register_services(registry, settings, {});
                save::register_services(registry, {.game = "Test", .build = "1"});
                ASSERT_TRUE(manager.register_services(context));
                registry.require<save::SaveSystem>();

                di::ServiceContainer container(m_allocator);
                ASSERT_TRUE(container.construct(registry));
                di::ServiceLifecycle lifecycle(m_allocator);
                ASSERT_TRUE(lifecycle.initialize(registry, container));
                auto&      saves = container.get<save::SaveSystem>();
                const auto wait  = [&](save::SaveState expected) {
                    while (saves.get_status().state != expected) {
                        saves.update();
                        if (saves.get_capture_count()) {
                            saves.capture(0); // The plugin has the only section.
                        }

                        std::this_thread::yield();
                    }
                };
                action(saves, wait);
            }

        private:
            [[nodiscard]] static std::string get_program_folder() {
                char buffer[1'024];
                return std::string(platform::get_known_path(platform::KnownFolder::Executable, buffer).value());
            }

        protected:
            const schema::Type*          m_storage[4]{};
            schema::TypeRegistry         m_types{m_storage};
            std::vector<std::string>     m_paths;
            std::vector<AvailablePlugin> m_available;
        };

        TEST_F(SavePluginTest, SavesAndRestoresSectionOfPlugin) {
            QuestStage stage{12};
            run(stage, [](save::SaveSystem& saves, auto&& wait) {
                ASSERT_TRUE(saves.request_save("slot_1"));
                wait(save::SaveState::Idle);
                EXPECT_TRUE(saves.get_status().last_save);
            });

            QuestStage next;
            run(next, [&](save::SaveSystem& saves, auto&& wait) {
                ASSERT_TRUE(saves.open("slot_1"));
                wait(save::SaveState::Open);
                EXPECT_EQ(next.value, 0u);
                ASSERT_TRUE(saves.load());
                EXPECT_EQ(next.value, 12u);
                saves.reset();
                EXPECT_EQ(next.value, 0u);
            });
        }

    } // namespace

} // namespace wmoge::plugin
