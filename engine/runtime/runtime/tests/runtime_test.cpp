// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/asset_source.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/debug_ui/debug_menu.hpp>
#include <wmoge/debug_ui/debug_ui_services.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/ecs_services.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/platform/event.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/runtime/runtime.hpp>
#include <wmoge/runtime/runtime_services.hpp>
#include <wmoge/runtime/simulation_settings.generated.hpp>
#include <wmoge/schema/schema_services.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/world_manager.hpp>
#include <wmoge/world/world_services.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace wmoge::runtime {

    namespace {

        using namespace ecs;
        using platform::Duration;
        using std::chrono::microseconds;

        struct Order {
            static constexpr StringView NAME = "runtime_test.order";

            u32 index = 0;
        };

        /** @brief World data with everything that the systems do. */
        struct Journal {
            static constexpr StringView NAME = "runtime_test.journal";

            u32              logic_count   = 0;
            u32              tick_count    = 0;
            u32              frame_count   = 0;
            u32              cleanup_count = 0;
            u32              sent          = 0;
            u64              next_tick     = 0;
            f64              logic_time    = 0.0;
            f64              tick_time     = 0.0;
            f32              frame_time    = 0.0f;
            f32              real_time     = 0.0f;
            f32              tick_fraction = 0.0f;
            bool             is_ordered    = true;
            std::vector<u32> receipts;

            std::vector<debug_draw::DebugLine> lines; ///< Collected in the last frame.
        };

        void run_logic(Context& context, Query<WriteWorld<Journal>, Send<Order>> query) {
            Journal& journal = query.write_data<Journal>();
            ++journal.logic_count;
            journal.logic_time += static_cast<f64>(context.delta_time);
            journal.is_ordered = journal.is_ordered && context.tick == journal.next_tick;
            query.send_to_world(Order{journal.sent++});
        }

        void run_tick(Context& context, Query<WriteWorld<Journal>> query) {
            Journal& journal   = query.write_data<Journal>();
            journal.is_ordered = journal.is_ordered && context.tick == journal.next_tick;
            ++journal.next_tick;
            ++journal.tick_count;
            journal.tick_time += static_cast<f64>(context.delta_time);
        }

        void receive(Context&, Query<Receive<Order>, WriteWorld<Journal>> query) {
            query.each([&](const Order& order) {
                Journal& journal = query.write_data<Journal>();
                if (journal.receipts.size() <= order.index) {
                    journal.receipts.resize(order.index + 1);
                }

                ++journal.receipts[order.index];
            });
        }

        void run_frame(Context& context, Query<WriteWorld<Journal>, ReadWorld<world::WorldTime>> query) {
            Journal&                journal = query.write_data<Journal>();
            const world::WorldTime& time    = query.read_data<world::WorldTime>();
            ++journal.frame_count;
            journal.frame_time    = context.delta_time;
            journal.real_time     = time.real_delta_time;
            journal.tick_fraction = time.tick_fraction;
        }

        void clean_up(Context&, Query<WriteWorld<Journal>> query) {
            ++query.write_data<Journal>().cleanup_count;
        }

        void idle(Context&, Query<ReadWorld<Journal>>) {}

        struct Point {
            static constexpr StringView NAME = "runtime_test.point";

            f32 x = 0.0f;
        };

        /** @brief Draw a line per entity from several threads. The end tells the system. */
        template<i32 System>
        void draw_points(Context&, Query<Read<Point>, ReadWorld<debug_draw::DebugDraw>> query) {
            const debug_draw::DebugDraw& draw = query.read_data<debug_draw::DebugDraw>();
            query.each([&](const Point& point) {
                draw.line({point.x, 0.0f, 0.0f}, {static_cast<f32>(System), 0.0f, 0.0f});
            });
        }

        /** @brief Stands for the system that copies the shapes into the frame packet. */
        void
        collect_lines(Context&, [[maybe_unused]] Query<WriteWorld<debug_draw::DebugDraw>, WriteWorld<Journal>> query) {
#if WG_ENABLE_NON_RETAIL
            const auto lines = query.write_data<debug_draw::DebugDraw>().get_lines();
            query.write_data<Journal>().lines.assign(lines.begin(), lines.end());
#endif
        }

        class TextSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                text.append(message.text);
                text.push_back('\n');
            }

            std::string text;
        };

        /** @brief Provides no assets. */
        class EmptySource final : public asset::AssetSource {
        public:
            [[nodiscard]] const asset::Manifest& get_manifest() const noexcept override { return m_manifest; }
            [[nodiscard]] io::FileHandle get_file(u32) const noexcept override { return {}; }
            [[nodiscard]] StringView get_path(u32) const noexcept override { return {}; }

        private:
            asset::Manifest m_manifest;
        };

        constexpr StringView AFTER_BEGIN[]  = {"begin_frame"};
        constexpr StringView AFTER_WORLDS[] = {"update_worlds"};
        constexpr StringView AFTER_ASSETS[] = {"update_assets"};
        constexpr StringView AFTER_LOGIC[]  = {"simulate_logic"};
        constexpr StringView AFTER_TICKS[]  = {"simulate_ticks"};
        constexpr StringView AFTER_FRAME[]  = {"simulate_frame"};

        [[nodiscard]] std::vector<jobs::JobNodeDesc> make_frame() {
            return {
                {.name = "begin_frame", .after = {}, .grain = {}, .priority = {}},
                {.name = "update_worlds", .after = AFTER_BEGIN, .grain = {}, .priority = {}},
                {.name = "update_assets", .after = AFTER_WORLDS, .grain = {}, .priority = {}},
                {.name = "simulate_logic", .after = AFTER_ASSETS, .grain = {}, .priority = {}},
                {.name = "simulate_ticks", .after = AFTER_LOGIC, .grain = {}, .priority = {}},
                {.name = "simulate_frame", .after = AFTER_TICKS, .grain = {}, .priority = {}},
                {.name = "end_frame", .after = AFTER_FRAME, .grain = {}, .priority = {}},
            };
        }

        /** @brief Lists written in C++ instead of files. */
        class TestLoader final : public RuntimeLoader {
        public:
            struct Kind {
                StringView               name;
                std::vector<SystemEntry> logic;
                std::vector<SystemEntry> tick;
                std::vector<SystemEntry> frame;
            };

            [[nodiscard]] Result<RuntimeFiles> load(io::FileSystem&, Allocator&, const RuntimeFileNames&) override {
                for (const Kind& kind : kinds) {
                    m_worlds.push_back(
                        {.name = kind.name, .logic = kind.logic, .tick = kind.tick, .frame = kind.frame}
                    );
                }

                return RuntimeFiles{
                    .frame      = {.name = "frame", .nodes = frame},
                    .worlds     = m_worlds,
                    .has_errors = has_errors,
                };
            }

            void release() override { m_worlds.clear(); }

            std::vector<jobs::JobNodeDesc> frame = make_frame();
            std::vector<Kind>              kinds = {
                {"game", {{"run_logic"}, {"sync"}}, {{"run_tick"}, {"receive"}}, {{"run_frame"}, {"clean_up"}}},
                {"menu", {}, {}, {{"run_frame"}}},
                {"idle", {{"idle"}}, {{"idle_tick"}}, {{"idle_frame"}}},
                {"empty", {}, {}, {}},
                {"draw", {{"draw_first"}}, {{"draw_second"}, {"draw_third"}}, {{"draw_fourth"}, {"collect_lines"}}},
            };
            bool has_errors = false;

        private:
            std::vector<WorldDefinitionDesc> m_worlds;
        };

        class RuntimeTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
            }

            void TearDown() override {
                if (m_lifecycle) {
                    m_lifecycle->shutdown();
                    m_lifecycle.reset();
                    m_container.reset();
                    m_registry.reset();
                }

                m_settings.reset();
                m_files.shutdown();
                log::shutdown();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            [[nodiscard]] Status start(const std::string& settings = {}, u32 workers = 2) {
                if (!m_has_debug_menu) {
                    WG_TRY(m_files.initialize({}));
                }

                WG_TRY(schema::register_world(m_types));
                WG_TRY(schema::register_runtime(m_types));
                m_types.freeze();
                m_settings = std::make_unique<config::Settings>(m_allocator);
                WG_TRY(m_settings->initialize(m_types));
                m_settings->apply(config::Layer::Game, settings, "test");

                m_registry  = std::make_unique<di::ServiceRegistry>(m_allocator);
                m_container = std::make_unique<di::ServiceContainer>(m_allocator);
                m_lifecycle = std::make_unique<di::ServiceLifecycle>(m_allocator);
                WG_TRY(m_registry->initialize({}));
                m_registry->bind<Allocator>().to_instance(m_allocator);
                m_registry->bind<schema::TypeRegistry>().to_instance(m_types);
                io::register_services(*m_registry, m_files, {});
                config::register_services(*m_registry, *m_settings, {});
                jobs::JobSystemDesc jobs;
                jobs.frame_worker_count      = workers;
                jobs.background_worker_count = workers ? 1u : 0u;
                jobs::register_services(*m_registry, jobs);
                ecs::register_services(*m_registry);
                world::register_services(*m_registry, {}, {});
                asset::register_services(*m_registry, {.source = &m_source});
                runtime::register_services(*m_registry, {.loader = &m_loader, .log_lists = true});
#if WG_ENABLE_NON_RETAIL
                if (m_has_debug_menu) {
                    debug_ui::register_services(*m_registry);
                    asset::register_debug_ui(*m_registry);
                    runtime::register_debug_ui(*m_registry);
                    m_registry->require<debug_ui::DebugMenu>();
                }
#endif
                m_registry->require<Runtime>();
                m_registry->require<world::WorldManager>();
                m_registry->require<Registry>();
                m_registry->require<jobs::JobRegistry>();
                WG_TRY(m_container->construct(*m_registry));
                WG_TRY(m_lifecycle->initialize(*m_registry, *m_container));

                auto& systems = m_container->get<Registry>();
                systems.add_world_data<Journal>();
                systems.add_message<Order>();
                systems.add_component<Point>();
                systems.add("draw_first"_sid, &draw_points<0>, {.parallel = Parallel::Entities, .grain = 16});
                systems.add("draw_second"_sid, &draw_points<1>, {.parallel = Parallel::Entities, .grain = 16});
                systems.add("draw_third"_sid, &draw_points<2>, {.parallel = Parallel::Entities, .grain = 16});
                systems.add("draw_fourth"_sid, &draw_points<3>, {.parallel = Parallel::Entities, .grain = 16});
                systems.add("collect_lines"_sid, &collect_lines, {.parallel = Parallel::Single});
                systems.add("run_logic"_sid, &run_logic, {.parallel = Parallel::Single});
                systems.add("run_tick"_sid, &run_tick, {.parallel = Parallel::Single});
                systems.add("receive"_sid, &receive, {.parallel = Parallel::Single});
                systems.add("run_frame"_sid, &run_frame, {.parallel = Parallel::Single});
                systems.add("clean_up"_sid, &clean_up, {.parallel = Parallel::Single, .runs_inactive = true});
                for (const StringId name : {"idle"_sid, "idle_tick"_sid, "idle_frame"_sid}) {
                    systems.add(name, &idle, {.parallel = Parallel::Single});
                }

                WG_TRY(m_container->get<jobs::JobRegistry>().add_single("custom"_sid, &count_custom, {.data = this}));
                m_runtime = &m_container->get<Runtime>();
                return m_runtime->start(*m_container);
            }

            static void count_custom(jobs::JobContext&, void* data) noexcept {
                ++static_cast<RuntimeTest*>(data)->m_custom_count;
            }

            [[nodiscard]] world::WorldHandle create(StringId kind) {
                const auto world = m_runtime->create_world(kind);
                EXPECT_TRUE(world);
                return world.value();
            }

            [[nodiscard]] Journal& get_journal(world::WorldHandle world) {
                return get_world(world).get_entities().get_data<Journal>();
            }

            [[nodiscard]] world::World& get_world(world::WorldHandle world) {
                return m_container->get<world::WorldManager>().get(world);
            }

            void run(u32 count, Duration time) {
                for (u32 i = 0; i < count; ++i) {
                    ASSERT_TRUE(m_runtime->execute_frame(time));
                }
            }

            SystemAllocator                       m_allocator{0};
            TextSink                              m_sink;
            io::FileSystem                        m_files;
            const schema::Type*                   m_type_storage[64] = {};
            schema::TypeRegistry                  m_types{m_type_storage};
            std::unique_ptr<config::Settings>     m_settings;
            EmptySource                           m_source;
            TestLoader                            m_loader;
            std::unique_ptr<di::ServiceRegistry>  m_registry;
            std::unique_ptr<di::ServiceContainer> m_container;
            std::unique_ptr<di::ServiceLifecycle> m_lifecycle;
            Runtime*                              m_runtime        = nullptr;
            bool                                  m_has_debug_menu = false;
            u32                                   m_custom_count   = 0;
            u64                                   m_sequence       = 0;
        };

        TEST_F(RuntimeTest, RunsLogicOncePerFrameAtEveryRate) {
            ASSERT_TRUE(start());
            for (const u32 rate : {144u, 60u, 30u}) {
                const world::WorldHandle world = create("game"_sid);
                run(rate * 10, microseconds(1'000'000 / rate));
                Journal& journal = get_journal(world);
                EXPECT_EQ(journal.logic_count, rate * 10);
                EXPECT_EQ(journal.frame_count, rate * 10);
                EXPECT_NEAR(journal.tick_count, 600, 1) << rate;
                EXPECT_NEAR(journal.logic_time, 10.0, 0.01);
                EXPECT_NEAR(journal.tick_time, 10.0, 0.02);
                EXPECT_TRUE(journal.is_ordered);
                EXPECT_GE(journal.tick_fraction, 0.0f);
                EXPECT_LE(journal.tick_fraction, 1.0f);

                // Every message is handled once, also those of frames without a tick.
                EXPECT_EQ(journal.sent, rate * 10);
                EXPECT_GE(journal.receipts.size() + 5, journal.sent);
                EXPECT_TRUE(std::ranges::all_of(journal.receipts, [](u32 count) { return count == 1; }));
                m_runtime->destroy_world(world);
            }
        }

        TEST_F(RuntimeTest, LimitsAStallAndFollowsTheSettings) {
            ASSERT_TRUE(start("simulation.tick_rate = 100\nsimulation.max_ticks_per_frame = 3"));
            const world::WorldHandle world = create("game"_sid);
            run(1, std::chrono::seconds(5));
            Journal& journal = get_journal(world);
            EXPECT_EQ(journal.logic_count, 1u);
            EXPECT_EQ(journal.tick_count, 3u);
            EXPECT_NEAR(journal.logic_time, 0.03, 1e-6);
            EXPECT_NEAR(journal.tick_time, 0.03, 1e-6);
            EXPECT_EQ(journal.real_time, 5.0f);
            run(1, std::chrono::milliseconds(10));
            EXPECT_EQ(journal.tick_count, 4u);
        }

        TEST_F(RuntimeTest, PausesAndSlowsWorlds) {
            ASSERT_TRUE(start());
            const world::WorldHandle paused   = create("game"_sid);
            const world::WorldHandle slow     = create("game"_sid);
            const world::WorldHandle inactive = create("game"_sid);
            const world::WorldHandle menu     = create("menu"_sid);
            const world::WorldHandle empty    = create("empty"_sid);
            get_world(paused).get_clock().set_paused(true);
            get_world(slow).get_clock().set_time_scale(0.5f);
            m_runtime->set_active(inactive, false);
            run(30, std::chrono::milliseconds(20));
            EXPECT_EQ(get_journal(paused).logic_count, 0u);
            EXPECT_EQ(get_journal(paused).tick_count, 0u);
            EXPECT_EQ(get_journal(paused).frame_count, 30u);
            EXPECT_EQ(get_journal(paused).frame_time, 0.0f);
            EXPECT_FLOAT_EQ(get_journal(paused).real_time, 0.02f);
            EXPECT_EQ(get_journal(slow).logic_count, 30u);
            EXPECT_NEAR(get_journal(slow).tick_count, 18, 1);
            EXPECT_EQ(get_journal(inactive).frame_count, 0u);
            EXPECT_EQ(get_journal(inactive).cleanup_count, 30u);
            EXPECT_EQ(get_world(inactive).get_clock().get_time(), 0.0);
            EXPECT_EQ(get_journal(menu).logic_count, 0u);
            EXPECT_EQ(get_journal(menu).frame_count, 30u);
            EXPECT_NEAR(get_world(empty).get_clock().get_time(), 0.6, 1e-6);

            get_world(paused).get_clock().set_paused(false);
            m_runtime->set_active(inactive, true);
            m_runtime->destroy_world(slow);
            run(10, std::chrono::milliseconds(20));
            EXPECT_EQ(get_journal(paused).logic_count, 10u);
            EXPECT_EQ(get_journal(inactive).logic_count, 10u);
            EXPECT_EQ(get_journal(menu).frame_count, 40u);
            EXPECT_EQ(m_runtime->create_world("unknown"_sid).status(), StatusCode::NotFound);
        }

        TEST_F(RuntimeTest, RunsJobsOfOtherModules) {
            constexpr StringView AFTER_END[] = {"end_frame"};
            m_loader.frame.push_back({.name = "custom", .after = AFTER_END, .grain = {}, .priority = {}});
            ASSERT_TRUE(start({}, 0));
            const world::WorldHandle world = create("game"_sid);
            run(3, std::chrono::milliseconds(20));
            EXPECT_EQ(m_custom_count, 3u);
            EXPECT_EQ(get_journal(world).logic_count, 3u);
        }

        TEST_F(RuntimeTest, ReportsAllErrorsTogether) {
            m_loader.has_errors    = true;
            m_loader.frame[3].name = "simulate_magic";
            m_loader.kinds[0].logic.push_back({"no_such_system"});
            m_loader.kinds[1].frame.push_back({"no_other_system"});
            EXPECT_EQ(start(), StatusCode::InvalidArgument);
            log::flush();
            for (const char* const text : {"simulate_magic", "no_such_system", "no_other_system"}) {
                EXPECT_NE(m_sink.text.find(text), std::string::npos) << text;
            }
        }

        TEST_F(RuntimeTest, FailsWithBrokenFilesOnly) {
            m_loader.has_errors = true;
            EXPECT_EQ(start(), StatusCode::InvalidArgument);
        }

        TEST_F(RuntimeTest, SteadyFramesAllocateNothing) {
            ASSERT_TRUE(start());
            constexpr u32                   WORLD_COUNT = 8;
            std::vector<world::WorldHandle> worlds;
            for (u32 i = 0; i < WORLD_COUNT; ++i) {
                worlds.push_back(create(i % 2 ? "idle"_sid : "empty"_sid));
            }

            const auto time = std::chrono::milliseconds(17);
            run(20, time);
            constexpr u32 FRAMES   = 2'000;
            const u64     sequence = memory::get_allocation_sequence();
            const auto    begin    = platform::Clock::now();
            run(FRAMES, time);
            const auto elapsed = std::chrono::duration<f64, std::micro>(platform::Clock::now() - begin).count();
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);

            for (const world::WorldHandle world : worlds) {
                m_runtime->destroy_world(world);
            }

            const auto empty_begin = platform::Clock::now();
            run(FRAMES, time);
            const auto empty = std::chrono::duration<f64, std::micro>(platform::Clock::now() - empty_begin).count();
            std::printf(
                "[ MEASURE  ] frame without worlds %.1f us, with 4 empty and 4 idle worlds %.1f us\n",
                empty / FRAMES,
                elapsed / FRAMES
            );
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(RuntimeTest, CollectsDebugDrawOfParallelSystems) {
            constexpr u32 COUNT = 1'000;
            ASSERT_TRUE(start());
            const auto handle = m_runtime->create_world("draw"_sid, {.has_debug_draw = true});
            ASSERT_TRUE(handle);
            world::World& world = get_world(handle.value());
            for (u32 i = 0; i < COUNT; ++i) {
                world.get_entities().add(world.get_entities().create(), Point{static_cast<f32>(i)});
            }

            Journal&   journal      = get_journal(handle.value());
            const auto expect_lines = [&] {
                std::vector<u32> found(COUNT * 4);
                for (const debug_draw::DebugLine& line : journal.lines) {
                    ++found[static_cast<usize>(line.end.x) * COUNT + static_cast<usize>(line.start.x)];
                }

                EXPECT_EQ(found, std::vector<u32>(found.size(), 1u));
            };
            run(1, std::chrono::milliseconds(50)); // Several ticks.
            EXPECT_GT(world.get_clock().get_tick_count(), 1u);
            expect_lines();
            const u64 ticks = world.get_clock().get_tick_count();
            run(1, std::chrono::microseconds(10)); // No tick.
            EXPECT_EQ(world.get_clock().get_tick_count(), ticks);
            expect_lines();
            world.get_clock().set_paused(true);
            run(1, std::chrono::milliseconds(50));
            expect_lines();

            const u64 sequence = memory::get_allocation_sequence();
            run(20, std::chrono::milliseconds(20));
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
            m_runtime->destroy_world(handle.value());
            run(1, std::chrono::milliseconds(20));
        }

        TEST_F(RuntimeTest, DrawsNothingInWorldsWithoutDebugDraw) {
            ASSERT_TRUE(start());
            const world::WorldHandle world = create("draw"_sid);
            get_world(world).get_entities().add(get_world(world).get_entities().create(), Point{});
            run(2, std::chrono::milliseconds(20));
            EXPECT_TRUE(get_journal(world).lines.empty());
        }

        class RuntimeDebugUiTest : public RuntimeTest {
        protected:
            void SetUp() override {
                RuntimeTest::SetUp();
                m_has_debug_menu = true;
                ASSERT_TRUE(m_files.initialize({}));
                ASSERT_TRUE(m_files.add_root({
                    .name              = "user",
                    .folder            = get_folder(),
                    .access            = io::RootAccess::ReadWrite,
                    .create_if_missing = true,
                }));
                ASSERT_TRUE(start());
                m_menu = &m_container->get<debug_ui::DebugMenu>();
            }

            [[nodiscard]] static std::string get_folder() {
                char buffer[1'024];
                return std::string(platform::get_known_path(platform::KnownFolder::Executable, buffer).value())
                       + "/runtime_debug_ui_test";
            }

            void press(std::initializer_list<platform::Key> keys) {
                for (const platform::Key key : keys) {
                    platform::Event event{};
                    event.type = platform::EventType::KeyPressed;
                    event.key  = {.key = key, .modifiers = {}};
                    m_menu->process(event);
                    run(1, std::chrono::milliseconds(10));
                }
            }

            /** @brief Open a panel below the previous one. They are sorted by name. */
            void open(u32 distance) {
                using platform::Key;
                press({Key::F1});
                for (u32 i = 0; i < distance; ++i) {
                    press({Key::Down});
                }

                press({Key::Enter});
                run(2, std::chrono::milliseconds(10));
            }

            /** @brief Return all letters in the order of drawing. */
            [[nodiscard]] std::string get_text() const {
                std::string text;
                for (const debug_ui::DebugQuad& quad : m_menu->get_quads()) {
                    if (quad.glyph) {
                        text.push_back(static_cast<char>(quad.glyph));
                    }
                }

                return text;
            }

            debug_ui::DebugMenu* m_menu = nullptr;
        };

        TEST_F(RuntimeDebugUiTest, ShowsStatisticsWithoutAllocations) {
            static_cast<void>(create("game"_sid));
            const StringView expected[] =
                {"Beingloaded", "simulate_ticks", "Backgroundtasks", "root", "Exportchanges", "World1,ready"};
            for (u32 i = 0; i < std::size(expected); ++i) {
                open(i ? 1 : 0);
                const u64 sequence = memory::get_allocation_sequence();
                run(5, std::chrono::milliseconds(10));
                EXPECT_EQ(memory::get_allocation_sequence(), sequence);
                EXPECT_NE(get_text().find(expected[i]), std::string::npos) << get_text();
                press({platform::Key::Escape, platform::Key::Escape});
                EXPECT_FALSE(m_menu->is_open());
            }
        }

        TEST_F(RuntimeDebugUiTest, PausesWorldInTheSameFrame) {
            const world::WorldHandle world = create("game"_sid);
            open(5);
            const f64 time = get_world(world).get_clock().get_time();
            EXPECT_GT(time, 0.0);
            press({platform::Key::Enter});
            EXPECT_TRUE(get_world(world).get_clock().is_paused());
            EXPECT_EQ(get_world(world).get_clock().get_time(), time);
            press({platform::Key::Enter});
            EXPECT_GT(get_world(world).get_clock().get_time(), time);
        }

        TEST_F(RuntimeDebugUiTest, ExportsLiveSettings) {
            using platform::Key;
            open(4);
            const auto& settings = m_settings->get<SimulationSettings>();
            EXPECT_NE(get_text().find("tick_rate60"), std::string::npos) << get_text();
            press({Key::Down, Key::Left});
            EXPECT_EQ(settings.max_ticks_per_frame, 3u);
            EXPECT_EQ(settings.tick_rate, 60u);
            press({Key::Up, Key::Enter});
            while (get_text().find("Writtento") == std::string::npos) {
                run(1, std::chrono::milliseconds(1));
            }

            const auto file = m_files.open("user:/live_changes.cfg");
            ASSERT_TRUE(file);
            std::string text(static_cast<usize>(m_files.get_size(file.value())), ' ');
            ASSERT_TRUE(m_files.read(file.value(), 0, std::as_writable_bytes(Span<char>(text))));
            m_files.close(file.value());
            EXPECT_EQ(text, "simulation.max_ticks_per_frame = 3\n");
        }
#endif

    } // namespace

} // namespace wmoge::runtime
