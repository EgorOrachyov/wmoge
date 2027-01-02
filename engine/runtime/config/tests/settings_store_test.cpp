// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/config_test/options.generated.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/io_services.hpp>

#include "io_test_utils.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <semaphore>
#include <string>
#include <thread>

namespace wmoge::config {

    namespace {

        using fixture::Quality;
        using fixture::RenderOptions;
        using fixture::WindowOptions;

        constexpr StringView PATH = "user:/settings.cfg";

        class SettingsStoreTest : public io::test::IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                static_cast<void>(m_files.remove_file(PATH));
                ASSERT_TRUE(schema::register_config_test(m_types));
                m_types.freeze();
            }

            /** @brief One run of a program with settings, the store and its services. */
            struct Session {
                explicit Session(SettingsStoreTest& test)
                    : settings(test.m_allocator),
                      registry(test.m_allocator),
                      container(test.m_allocator),
                      lifecycle(test.m_allocator) {
                    EXPECT_TRUE(settings.initialize(test.m_types));
                    settings.apply(Layer::Game, "render.scale = 0.5\nrender.seed = 7", "game.cfg");
                    if (test.m_files.get_info(PATH)) {
                        settings.apply(Layer::Player, test.read_text(PATH), PATH);
                    }

                    const StringView arguments[] = {"--set", "render.vsync=false", "--set", "render.seed=8"};
                    settings.apply_command_line(arguments);

                    EXPECT_TRUE(registry.initialize({}));
                    io::register_services(registry, test.m_files, {.thread_count = 2, .max_requests = 8});
                    register_services(registry, settings, {});
                    registry.require<SettingsStore>();
                    registry.require<io::AsyncIo>();
                    EXPECT_TRUE(container.construct(registry));
                    EXPECT_TRUE(lifecycle.initialize(registry, container));
                    store = &container.get<SettingsStore>();
                }

                void wait() {
                    while (store->is_saving()) {
                        store->update();
                        std::this_thread::yield();
                    }
                }

                Settings             settings;
                di::ServiceRegistry  registry;
                di::ServiceContainer container;
                di::ServiceLifecycle lifecycle;
                SettingsStore*       store = nullptr;
            };

        protected:
            const schema::Type*  m_storage[8]{};
            schema::TypeRegistry m_types{m_storage};
        };

        TEST_F(SettingsStoreTest, SavesOnlyChangedOptions) {
            {
                Session session(*this);
                session.store->save();
                session.wait();
                EXPECT_TRUE(session.store->get_save_status());
                EXPECT_EQ(read_text(PATH), "");

                RenderOptions options = session.settings.get<RenderOptions>();
                EXPECT_FALSE(options.vsync);
                options.scale   = 0.1f + 0.6f;
                options.quality = Quality::Low;
                ASSERT_TRUE(session.store->store(options));
                EXPECT_EQ(session.settings.get<RenderOptions>().scale, options.scale);
                session.store->save();
                session.wait();
                EXPECT_EQ(read_text(PATH), "render.quality = Low\nrender.scale = 0.70000005\n");

                options.scale = 0.5f;
                ASSERT_TRUE(session.store->store(options));
                session.store->save();
                session.wait();
                EXPECT_EQ(read_text(PATH), "render.quality = Low\n");
            }

            Session next(*this);
            EXPECT_EQ(next.settings.get<RenderOptions>().quality, Quality::Low);
            RenderOptions options = next.settings.get<RenderOptions>();
            options.seed          = 9;
            ASSERT_TRUE(next.store->store(options));
            next.store->save();
            next.wait();
            EXPECT_EQ(read_text(PATH), "render.quality = Low\nrender.seed = 9\n");
        }

        TEST_F(SettingsStoreTest, RejectsInvalidChangesAsAWhole) {
            Session             session(*this);
            const RenderOptions before  = session.settings.get<RenderOptions>();
            const auto          rejects = [&](auto change) {
                RenderOptions options = before;
                options.gamma         = 1.0;
                change(options);
                EXPECT_EQ(session.store->store(options).get_code(), StatusCode::InvalidArgument);
                EXPECT_EQ(session.settings.get<RenderOptions>().gamma, before.gamma);
            };
            rejects([](RenderOptions& options) { options.scale = 3.0f; });
            rejects([](RenderOptions& options) { options.scale = std::numeric_limits<f32>::quiet_NaN(); });
            rejects([](RenderOptions& options) { options.quality = static_cast<Quality>(2); });
            rejects([](RenderOptions& options) { options.max_lights = 1; });

            WindowOptions window = session.settings.get<WindowOptions>();
            for (const StringView name : {" a", "a ", "a\nb", "\xff", "1234567890123"}) {
                window.player_name.assign(name);
                EXPECT_EQ(session.store->store(window).get_code(), StatusCode::InvalidArgument) << name;
            }
            window.player_name.assign("# a = b");
            EXPECT_TRUE(session.store->store(window));
        }

        TEST_F(SettingsStoreTest, EveryValueSurvivesSaving) {
            RenderOptions options;
            {
                Session session(*this);
                options         = session.settings.get<RenderOptions>();
                options.vsync   = true;
                options.scale   = std::nextafter(1.0f, 2.0f);
                options.gamma   = std::numeric_limits<f64>::max();
                options.quality = Quality::Medium;
                options.seed    = std::numeric_limits<i64>::min();
                options.mask    = 1;
                ASSERT_TRUE(session.store->store(options));

                WindowOptions window = session.settings.get<WindowOptions>();
                window.player_name.assign("# a\t= \xc3\xa9");
                ASSERT_TRUE(session.store->store(window));
                session.store->save();
            }

            Session              next(*this);
            const RenderOptions& loaded = next.settings.get<RenderOptions>();
            EXPECT_EQ(loaded.scale, options.scale);
            EXPECT_EQ(loaded.gamma, options.gamma);
            EXPECT_EQ(loaded.quality, options.quality);
            EXPECT_EQ(loaded.mask, options.mask);
            EXPECT_EQ(next.settings.get<WindowOptions>().player_name.view(), "# a\t= \xc3\xa9");
            EXPECT_NE(read_text(PATH).find("render.seed = -9223372036854775808\n"), std::string::npos);
        }

        TEST_F(SettingsStoreTest, SavesDuringAWriteAndAtShutdown) {
            {
                Session       session(*this);
                RenderOptions options = session.settings.get<RenderOptions>();
                for (i64 i = 100; i < 200; ++i) {
                    options.seed = i;
                    ASSERT_TRUE(session.store->store(options));
                    session.store->save();
                }

                EXPECT_TRUE(session.store->is_saving());
            }

            EXPECT_EQ(read_text(PATH), "render.seed = 199\n");
        }

        TEST_F(SettingsStoreTest, SavesOnceARequestSlotIsFree) {
            constexpr u32 THREADS  = 2;
            constexpr u32 REQUESTS = 8;
            struct Gate {
                std::counting_semaphore<> entered{0};
                std::counting_semaphore<> open{0};
            } gate;

            ASSERT_TRUE(m_files.write_file("user:/filler", io::test::as_data("filler"), io::Durability::Rebuildable));
            Session                      session(*this);
            io::AsyncIo&                 async = session.container.get<io::AsyncIo>();
            io::CompletionQueue          queue;
            const Result<io::FileHandle> file = m_files.open("user:/filler");
            ASSERT_TRUE(file);
            ASSERT_TRUE(queue.initialize({
                .allocator = m_allocator,
                .capacity  = THREADS + REQUESTS,
                .context   = &gate,
                .notify    = [](void* context, io::Completion completion) noexcept {
                    if (completion.user_data) {
                        static_cast<Gate*>(context)->entered.release();
                        static_cast<Gate*>(context)->open.acquire();
                    }
                },
            }));

            // Stop both threads, then fill all slots.
            for (u32 i = 0; i < THREADS; ++i) {
                ASSERT_TRUE(async.submit(io::ReadDesc{.file = file.value(), .queue = &queue, .user_data = 1}));
            }

            for (u32 i = 0; i < THREADS; ++i) {
                gate.entered.acquire();
            }

            for (u32 i = 0; i < REQUESTS; ++i) {
                EXPECT_TRUE(async.submit(io::ReadDesc{.file = file.value(), .queue = &queue}));
            }

            RenderOptions options = session.settings.get<RenderOptions>();
            options.seed          = 5;
            EXPECT_TRUE(session.store->store(options));
            session.store->save();
            session.store->update();
            EXPECT_TRUE(session.store->is_saving());
            gate.open.release(THREADS);
            session.wait();
            queue.drain([](const io::Completion&) {});
            m_files.close(file.value());
            EXPECT_TRUE(session.store->get_save_status());
            EXPECT_EQ(read_text(PATH), "render.seed = 5\n");
        }

        TEST_F(SettingsStoreTest, ReportsFailedSaves) {
            Session session(*this);
            ASSERT_TRUE(m_files.create_directories(PATH));
            session.store->save();
            session.wait();
            EXPECT_FALSE(session.store->get_save_status());
            EXPECT_TRUE(has_log("cannot save user:/settings.cfg"));
            ASSERT_TRUE(m_files.remove_directory(PATH));
            session.store->save();
            session.wait();
            EXPECT_TRUE(session.store->get_save_status());
        }

    } // namespace

} // namespace wmoge::config
