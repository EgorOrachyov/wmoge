// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/app/app_services.hpp>
#include <wmoge/app/app_settings.generated.hpp>
#include <wmoge/app/application.hpp>
#include <wmoge/app/frame_clock.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/platform/command_line.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/plugin/plugin_context.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::app {

    namespace {

        LogCategory LOG_TEST{.name = "test"};
        std::string g_calls; ///< Calls of the application, plugin and service in their order.

        class Service {
        public:
            Status initialize(const Status& status) noexcept {
                g_calls += "initialize ";
                return status;
            }

            void shutdown() noexcept { g_calls += "shutdown "; }
        };

        class MissingService {};

    } // namespace

} // namespace wmoge::app

template<>
struct wmoge::di::ServiceTraits<wmoge::app::Service> {
    static constexpr StringView NAME = "test.service";
};

template<>
struct wmoge::di::ServiceTraits<wmoge::app::MissingService> {
    static constexpr StringView NAME = "test.missing";
};

namespace wmoge::app {

    namespace {

        /** @brief Records all calls and fails where a test asks for it. */
        class TestApplication final : public Application {
        public:
            Status register_types(schema::TypeRegistry&) override {
                g_calls += "types ";
                return types_status;
            }

            Status register_services(ApplicationContext& context, di::ServiceRegistry& services) override {
                g_calls += "services ";
                project_name = context.project().name;
                services.bind<Service>().to_self().lifecycle(service_status);
                services.require<Service>();
                services.require<ApplicationContext>();
                services.require<ProjectInfo>();
                services.require<platform::CommandLine>();
                services.require<config::SettingsStore>();
                if (requires_missing) {
                    services.require<MissingService>();
                }

                return services_status;
            }

            Status start(ApplicationContext& context, di::ServiceContainer& services) override {
                g_calls += "start ";
                EXPECT_EQ(&services.get<ApplicationContext>(), &context);
                EXPECT_EQ(&services.get<ProjectInfo>(), &context.project());
                EXPECT_EQ(&services.get<platform::CommandLine>(), &context.command_line());
                m_context = &context;
                m_store   = &services.get<config::SettingsStore>();
                return start_status;
            }

            Result<Step> step() override {
                g_calls += "step ";
                return on_step ? on_step(*m_context, *m_store) : Result<Step>(Step::Exit);
            }

            void save_critical_data(Status reason) override {
                g_calls += "save ";
                save_reason = reason;
            }

            void stop() override { g_calls += "stop "; }

            Status      types_status;
            Status      services_status;
            Status      service_status;
            Status      start_status;
            Status      save_reason;
            bool        requires_missing = false;
            std::string project_name;

            std::function<Result<Step>(ApplicationContext&, config::SettingsStore&)> on_step;

        private:
            ApplicationContext*    m_context = nullptr;
            config::SettingsStore* m_store   = nullptr;
        };

        Status register_plugin_types(plugin::PluginContext&) {
            g_calls += "plugin_types ";
            return StatusCode::Ok;
        }

        Status register_plugin_services(plugin::PluginContext& context) {
            g_calls += "plugin_services ";
            EXPECT_NE(context.find<config::Settings>(), nullptr);
            return StatusCode::Ok;
        }

        constexpr plugin::PluginDesc PLUGIN{
            .name              = "test",
            .register_types    = &register_plugin_types,
            .register_services = &register_plugin_services,
        };

        const plugin::PluginDesc* get_plugin() noexcept {
            return &PLUGIN;
        }

        constexpr StringView              SELECTED[]  = {"test"};
        constexpr plugin::AvailablePlugin AVAILABLE[] = {
            {.name = "test", .entry = &get_plugin, .path = {}, .dependencies = {}}
        };

        class FailingLoader final : public ProjectLoader {
        public:
            Result<ProjectInfo> load(io::FileSystem&) override { return StatusCode::CorruptData; }
        };

        class AppTest : public testing::Test {
        protected:
            void SetUp() override {
                g_calls.clear();
                char       buffer[1025];
                const auto executable = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(executable);
                m_folder           = std::string(executable.value()) + "/wmoge_app_tests_data/"
                                     + testing::UnitTest::GetInstance()->current_test_info()->name();
                m_desc.name        = "app_test";
                m_desc.user_folder = m_folder;
                ASSERT_TRUE(m_files.initialize({}));
                ASSERT_TRUE(m_files.add_root({
                    .name              = "data",
                    .folder            = m_folder,
                    .access            = io::RootAccess::ReadWrite,
                    .create_if_missing = true,
                }));

                // Data of an earlier run.
                static_cast<void>(m_files.remove_file("data:/app_test/user/settings.cfg"));
                for (const std::string& path : find_logs()) {
                    ASSERT_TRUE(m_files.remove_file(path));
                }
            }

            /** @brief Run the application with the arguments of this process and check that nothing leaks. */
            int run() {
                const u64   sequence    = memory::get_allocation_sequence();
                const char* arguments[] = {"app_test"};
                const int   result      = app::run(m_application, m_desc, 1, arguments);
                EXPECT_EQ(memory::report_leaks_since(sequence), 0u);
                return result;
            }

            [[nodiscard]] std::vector<std::string> find_logs() {
                const std::string        folder = "data:/app_test/cache/logs";
                std::vector<std::string> paths;
                static_cast<void>(m_files.enumerate(folder, [&](const io::FolderEntry& entry) {
                    paths.push_back(folder + "/" + std::string(entry.name));
                }));
                std::ranges::sort(paths);
                return paths;
            }

            [[nodiscard]] std::string read(const std::string& path) {
                const auto file = m_files.open(path);
                EXPECT_TRUE(file) << path;
                if (!file) {
                    return {};
                }

                std::string text(m_files.get_size(file.value()), '\0');
                EXPECT_TRUE(m_files.read(file.value(), 0, std::as_writable_bytes(Span<char>(text))));
                m_files.close(file.value());
                return text;
            }

            TestApplication m_application;
            ApplicationDesc m_desc;
            io::FileSystem  m_files;
            std::string     m_folder;
        };

        TEST_F(AppTest, RunsAllStepsInOrder) {
            m_desc.project        = {.name = {}, .plugins = SELECTED, .renderers = {}, .available = AVAILABLE};
            u32 count             = 0;
            m_application.on_step = [&](auto&, auto&) { return ++count == 2 ? Step::Exit : Step::Continue; };
            EXPECT_EQ(run(), 0);
            EXPECT_EQ(g_calls, "types plugin_types services plugin_services initialize start step step stop shutdown ");
            EXPECT_EQ(m_application.project_name, "app_test");
        }

        TEST_F(AppTest, FailuresUndoTheStepsThatBegan) {
            // Foundation
            m_desc.name = "a/b";
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "");
            m_desc.name = "app_test";

            // Project
            FailingLoader loader;
            m_desc.loader = &loader;
            EXPECT_EQ(run(), 1);
            m_desc.loader = nullptr;
            for (const StringView name : {"../other", "con", "a:b", "ends."}) {
                m_desc.project.name = name;
                EXPECT_EQ(run(), 1);
            }

            m_desc.project.name = {};
            EXPECT_EQ(g_calls, "");

            // User folders
            m_desc.user_folder = "relative";
            EXPECT_EQ(run(), 1);
            m_desc.user_folder = m_folder;

            // Plugins
            m_desc.project.plugins = SELECTED;
            EXPECT_EQ(run(), 1);
            m_desc.project.plugins = {};
            EXPECT_EQ(g_calls, "");

            // Types
            m_application.types_status = StatusCode::InvalidArgument;
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types ");
            m_application.types_status = {};

            // Services
            g_calls.clear();
            m_application.services_status = StatusCode::OutOfMemory;
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types services ");
            m_application.services_status = {};

            g_calls.clear();
            m_application.requires_missing = true;
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types services ");
            m_application.requires_missing = false;

            g_calls.clear();
            m_application.service_status = StatusCode::SystemError;
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types services initialize shutdown ");
            m_application.service_status = {};

            // Start
            g_calls.clear();
            m_application.start_status = StatusCode::SystemError;
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types services initialize start stop shutdown ");
        }

        TEST_F(AppTest, FailedStepSavesCriticalDataOnce) {
            m_application.on_step = [](auto&, auto&) { return Result<Step>(StatusCode::DeviceLost); };
            EXPECT_EQ(run(), 1);
            EXPECT_EQ(g_calls, "types services initialize start step save stop shutdown ");
            EXPECT_EQ(m_application.save_reason, StatusCode::DeviceLost);
        }

        TEST_F(AppTest, ExitsOnRequestFromAnotherThread) {
            std::thread thread;
            m_application.on_step = [&](ApplicationContext& context, auto&) {
                if (!thread.joinable()) {
                    thread = std::thread([&] { context.request_exit(); });
                }

                return Step::Continue;
            };
            EXPECT_EQ(run(), 0);
            thread.join();
            EXPECT_TRUE(g_calls.ends_with("step stop shutdown "));
        }

        TEST_F(AppTest, KeepsPlayerOptionsBetweenRuns) {
            m_application.on_step = [](ApplicationContext& context, config::SettingsStore& store) {
                AppSettings settings = context.settings().get<AppSettings>();
                EXPECT_EQ(settings.frame_limit, 0u);
                settings.frame_limit = 60;
                EXPECT_TRUE(store.store(settings));
                store.save();
                return Step::Exit;
            };
            EXPECT_EQ(run(), 0);

            u32 frame_limit       = 0;
            m_application.on_step = [&](ApplicationContext& context, auto&) {
                frame_limit = context.settings().get<AppSettings>().frame_limit;
                return Step::Exit;
            };
            EXPECT_EQ(run(), 0);
            EXPECT_EQ(frame_limit, 60u);
        }

        TEST_F(AppTest, WritesAllMessagesToTheLogFile) {
            // Types are registered after the file was opened, but errors of the loader come before.
            class Loader final : public ProjectLoader {
            public:
                Result<ProjectInfo> load(io::FileSystem&) override {
                    WG_LOG_ERROR(LOG_TEST, "early message");
                    return ProjectInfo{.name = "app_test", .plugins = {}, .renderers = {}, .available = {}};
                }
            } loader;
            m_desc.loader         = &loader;
            m_application.on_step = [](auto&, auto&) {
                WG_LOG_ERROR(LOG_TEST, "late message");
                return Step::Exit;
            };
            EXPECT_EQ(run(), 0);

            const std::vector<std::string> logs = find_logs();
            ASSERT_EQ(logs.size(), 1u);
            const std::string text  = read(logs[0]);
            const usize       early = text.find("error test: early message\n");
            const usize       late  = text.find("error test: late message\n");
            EXPECT_NE(early, std::string::npos);
            EXPECT_NE(late, std::string::npos);
            EXPECT_LT(early, late);
        }

        TEST_F(AppTest, KeepsTheLogsOfTheLastRuns) {
            const std::string folder = "data:/app_test/cache/logs/";
            ASSERT_TRUE(m_files.write_file(folder + "app_test_other_20200101_000000_000.log", {}));
            for (char digit = '1'; digit <= '6'; ++digit) {
                ASSERT_TRUE(m_files.write_file(folder + "app_test_2020010" + digit + "_000000_000.log", {}));
            }

            EXPECT_EQ(run(), 0);
            const std::vector<std::string> logs = find_logs();
            ASSERT_EQ(logs.size(), 6u);
            EXPECT_EQ(logs[0], folder + "app_test_20200103_000000_000.log");
            EXPECT_EQ(logs[5], folder + "app_test_other_20200101_000000_000.log");
        }

        /** @brief Runs in a separate process, because Windows ignores the arguments of `run`. */
        TEST_F(AppTest, ReadsTheCommandLine) {
            SystemAllocator          allocator;
            platform::CommandLine    command_line(allocator);
            const auto               arguments = testing::internal::GetArgvs();
            std::vector<const char*> pointers;
            for (const std::string& argument : arguments) {
                pointers.push_back(argument.c_str());
            }

            if (std::ranges::find(arguments, "--set") == arguments.end()) {
                GTEST_SKIP() << "Runs with '--project <folder> --set app.frame_limit=30'";
            }

            u32 frame_limit       = 0;
            m_application.on_step = [&](ApplicationContext& context, auto&) {
                frame_limit = context.settings().get<AppSettings>().frame_limit;
                EXPECT_TRUE(context.file_system().get_info("project:/app_test.cpp"));
                return Step::Exit;
            };
            EXPECT_EQ(app::run(m_application, m_desc, static_cast<int>(pointers.size()), pointers.data()), 0);
            EXPECT_EQ(frame_limit, 30u);
        }

        TEST(FrameClockTest, CountsFramesAndLimitsTheElapsedTime) {
            FrameClock      clock;
            const FrameTime first = clock.begin_frame();
            EXPECT_EQ(first.index, 0u);
            EXPECT_EQ(first.elapsed.count(), 0);

            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            const FrameTime second = clock.begin_frame();
            EXPECT_EQ(second.index, 1u);
            EXPECT_GE(second.elapsed, std::chrono::milliseconds(5));
            EXPECT_LE(second.elapsed, FrameClock::MAX_ELAPSED);

            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            EXPECT_EQ(clock.begin_frame().elapsed, FrameClock::MAX_ELAPSED);
        }

        TEST(FrameClockTest, LimitsTheFrameRate) {
            FrameClock clock(100);
            static_cast<void>(clock.begin_frame());
            const auto start = platform::Clock::now();
            for (u32 i = 0; i < 10; ++i) {
                static_cast<void>(clock.begin_frame());
            }

            // Ten intervals, less the time between the first frame and the start of the measurement.
            EXPECT_GE(platform::Clock::now() - start, std::chrono::milliseconds(95));

            // A late frame starts at once, but the following one keeps the full interval.
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            static_cast<void>(clock.begin_frame());
            const auto late = platform::Clock::now();
            static_cast<void>(clock.begin_frame());
            EXPECT_GE(platform::Clock::now() - late, std::chrono::milliseconds(8));
        }

    } // namespace

} // namespace wmoge::app
