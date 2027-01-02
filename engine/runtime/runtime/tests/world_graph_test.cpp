// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/runtime/world_graph.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::runtime {

    namespace {

        using namespace ecs;

        struct Position {
            static constexpr StringView NAME = "test.position";

            i32 value = 0;
        };

        struct Speed {
            static constexpr StringView NAME = "test.speed";

            i32 value = 1;
        };

        struct Health {
            static constexpr StringView NAME = "test.health";

            i32 value = 0;
        };

        struct Target {
            static constexpr StringView NAME = "test.target";

            Entity entity;
        };

        struct Damage {
            static constexpr StringView NAME = "test.damage";

            i32 amount = 0;
        };

        struct Total {
            static constexpr StringView NAME = "test.total";

            i64 value = 0;
        };

        /** @brief Lets two systems find out whether they run at the same time. */
        struct Meeting {
            static constexpr StringView NAME = "test.meeting";

            std::atomic<u32>* arrived = nullptr;
            bool              is_met  = false;
        };

        struct OtherMeeting : Meeting {
            static constexpr StringView NAME = "test.other_meeting";
        };

        void move(Context&, Query<Write<Position>, Read<Speed>> query) {
            query.each([](Position& position, const Speed& speed) { position.value += speed.value; });
        }

        void shoot(Context&, Query<Read<Position>, Read<Target>, Send<Damage>> query) {
            query.each([&](const Position& position, const Target& target) {
                query.send(target.entity, Damage{position.value % 5});
            });
        }

        void apply_damage(Context&, Query<Receive<Damage>, Write<Health>> query) {
            query.each([](const Damage& damage, Health& health) { health.value -= damage.amount; });
        }

        void replace_weak(Context& context, Query<Read<Health>, Read<Target>> query) {
            query.each([&](Entity entity, const Health& health, const Target& target) {
                if (health.value < -20) {
                    const Entity copy = context.commands().create();
                    context.commands().add(copy, Health{health.value + 20});
                    context.commands().add(copy, target);
                    context.commands().add<Position>(copy);
                    context.commands().add<Speed>(copy);
                    context.commands().destroy(entity);
                }
            });
        }

        void add_up(Context&, Query<Read<Position>, Read<Health>, WriteWorld<Total>> query) {
            query.each([&](const Position& position, const Health& health) {
                query.write_data<Total>().value += position.value * 3 + health.value;
            });
        }

        void count_frame(Context&, Query<WriteWorld<Total>> query) {
            query.write_data<Total>().value += 1'000'000;
        }

        void meet(Meeting& meeting) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            meeting.arrived->fetch_add(1);
            while (meeting.arrived->load() < 2 && std::chrono::steady_clock::now() < end) {
                std::this_thread::yield();
            }

            meeting.is_met = meeting.arrived->load() == 2;
        }

        void meet_first(Context&, Query<WriteWorld<Meeting>> query) {
            meet(query.write_data<Meeting>());
        }

        void meet_second(Context&, Query<WriteWorld<OtherMeeting>> query) {
            meet(query.write_data<OtherMeeting>());
        }

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        class WorldGraphTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                m_pages = std::make_unique<PageAllocator>();
                ASSERT_TRUE(m_pages->initialize({
                    .page_size      = WORLD_PAGE_SIZE,
                    .page_alignment = MAX_ALIGNMENT,
                    .max_pages      = 8'192,
                }));
                m_registry = std::make_unique<Registry>(m_allocator);
                m_registry->add_component<Position>();
                m_registry->add_component<Speed>();
                m_registry->add_component<Health>();
                m_registry->add_component<Target>();
                m_registry->add_message<Damage>();
                m_registry->add_world_data<Total>();
                m_registry->add_world_data<Meeting>();
                m_registry->add_world_data<OtherMeeting>();
                m_registry->add("move"_sid, &move);
                m_registry->add("shoot"_sid, &shoot);
                m_registry->add("apply_damage"_sid, &apply_damage);
                m_registry->add("replace_weak"_sid, &replace_weak);
                m_registry->add("add_up"_sid, &add_up, {.parallel = Parallel::Single});
                m_registry->add("count_frame"_sid, &count_frame, {.parallel = Parallel::Single});
                m_registry->add("meet_first"_sid, &meet_first, {.parallel = Parallel::Single});
                m_registry->add("meet_second"_sid, &meet_second, {.parallel = Parallel::Single});
            }

            void TearDown() override {
                m_jobs.shutdown();
                m_graph.reset();
                m_definition.reset();
                m_registry.reset();
                EXPECT_EQ(m_pages->used(), 0u);
                m_pages.reset();
                log::shutdown();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            void start_jobs(u32 frame_workers) {
                jobs::JobSystemDesc desc;
                desc.frame_worker_count      = frame_workers;
                desc.background_worker_count = frame_workers ? 1u : 0u;
                ASSERT_TRUE(m_jobs.initialize(desc));
            }

            void define(const std::vector<SystemEntry>& tick, const std::vector<SystemEntry>& frame = {}) {
                Result<WorldDefinition> definition =
                    create_definition(*m_registry, {.name = "test", .tick = tick, .frame = frame});
                ASSERT_TRUE(definition);
                m_definition = std::make_unique<WorldDefinition>(std::move(definition).value());
                m_graph      = std::make_unique<WorldGraph>(m_allocator);
                ASSERT_TRUE(m_graph->initialize(*m_definition));
            }

            [[nodiscard]] std::unique_ptr<World> make_world(u32 entity_count = 0) {
                auto world =
                    std::make_unique<World>(*m_definition, WorldDesc{.allocator = *m_pages, .max_entities = 32'768});
                std::vector<Entity> entities;
                for (u32 i = 0; i < entity_count; ++i) {
                    entities.push_back(world->create());
                    world->add(entities[i], Position{static_cast<i32>(i)});
                    world->add(entities[i], Speed{static_cast<i32>(i % 3)});
                    if (i % 2 == 0) {
                        world->add<Health>(entities[i]);
                    }

                    world->add(entities[i], Target{entities[i / 6 * 2 % entities.size()]});
                }

                return world;
            }

            SystemAllocator                  m_allocator{0};
            SilentSink                       m_sink;
            std::unique_ptr<PageAllocator>   m_pages;
            std::unique_ptr<Registry>        m_registry;
            std::unique_ptr<WorldDefinition> m_definition;
            std::unique_ptr<WorldGraph>      m_graph;
            jobs::JobSystem                  m_jobs;
            u64                              m_sequence = 0;
        };

        [[nodiscard]] std::vector<SystemEntry> make_list(Parallel parallel, u32 grain) {
            return {
                {"move", parallel, grain},
                {"shoot", parallel, grain},
                {"apply_damage", parallel, grain},
                {"replace_weak", parallel, grain},
                {"sync"},
                {"add_up"},
            };
        }

        TEST_F(WorldGraphTest, MatchesTheSerialResultAtEveryLevel) {
            start_jobs(4);
            struct Level {
                Parallel parallel;
                u32      grain;
            };

            for (const Level& level : std::initializer_list<Level>{
                     {Parallel::Single, 1},
                     {Parallel::Archetypes, 1},
                     {Parallel::Chunks, 200},
                     {Parallel::Entities, 40},
                 }) {
                define(make_list(level.parallel, level.grain), {{"count_frame"}});
                const std::unique_ptr<World> serial   = make_world(6'000);
                const std::unique_ptr<World> threaded = make_world(6'000);
                WorldGraphInstance           instance(m_allocator);
                ASSERT_TRUE(instance.initialize(*m_graph, *threaded));
                for (u32 step = 0; step < 30; ++step) {
                    const ListKind list = step % 3 == 2 ? ListKind::Frame : ListKind::Tick;
                    ecs::run(*serial, list, {.tick = step});
                    instance.run(m_jobs, list, {.tick = step});
                    ASSERT_EQ(serial->get_data<Total>().value, threaded->get_data<Total>().value) << step;
                    ASSERT_EQ(serial->get_entity_count(), threaded->get_entity_count());
                }

                // Only the systems that replace entities make this number move.
                EXPECT_FALSE(serial->contains(Entity(0, 1)));
            }
        }

        TEST_F(WorldGraphTest, RunsIndependentSystemsAtTheSameTime) {
            start_jobs(3);
            define({{"meet_first"}, {"meet_second"}});
            const std::unique_ptr<World> world = make_world();
            std::atomic<u32>             arrived{0};
            world->get_data<Meeting>().arrived      = &arrived;
            world->get_data<OtherMeeting>().arrived = &arrived;
            WorldGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(*m_graph, *world));
            instance.run(m_jobs, ListKind::Tick, {});
            EXPECT_TRUE(world->get_data<Meeting>().is_met);
            EXPECT_TRUE(world->get_data<OtherMeeting>().is_met);
        }

        TEST_F(WorldGraphTest, WorldsShareAGraph) {
            start_jobs(2);
            define(make_list(Parallel::Chunks, 100));
            const std::unique_ptr<World> first  = make_world(1'000);
            const std::unique_ptr<World> second = make_world(500);
            WorldGraphInstance           first_instance(m_allocator);
            WorldGraphInstance           second_instance(m_allocator);
            ASSERT_TRUE(first_instance.initialize(*m_graph, *first));
            ASSERT_TRUE(second_instance.initialize(*m_graph, *second));
            first_instance.run(m_jobs, ListKind::Tick, {});
            const i64 total = first->get_data<Total>().value;
            EXPECT_NE(total, 0);
            EXPECT_EQ(second->get_data<Total>().value, 0);
            second_instance.run(m_jobs, ListKind::Tick, {});
            EXPECT_NE(second->get_data<Total>().value, 0);
            EXPECT_EQ(first->get_data<Total>().value, total);

            // An empty list does nothing.
            first_instance.run(m_jobs, ListKind::Frame, {});
        }

        TEST_F(WorldGraphTest, WorksWithoutWorkersAndSystems) {
            start_jobs(0);
            {
                define(make_list(Parallel::Chunks, 100));
                const std::unique_ptr<World> world  = make_world(1'000);
                const std::unique_ptr<World> serial = make_world(1'000);
                WorldGraphInstance           instance(m_allocator);
                ASSERT_TRUE(instance.initialize(*m_graph, *world));
                instance.run(m_jobs, ListKind::Tick, {});
                ecs::run(*serial, ListKind::Tick, {});
                EXPECT_EQ(world->get_data<Total>().value, serial->get_data<Total>().value);
            }

            define({});
            const std::unique_ptr<World> idle = make_world();
            WorldGraphInstance           idle_instance(m_allocator);
            ASSERT_TRUE(idle_instance.initialize(*m_graph, *idle));
            idle_instance.run(m_jobs, ListKind::Tick, {});
        }

        TEST_F(WorldGraphTest, SteadyTicksAllocateNothing) {
            start_jobs(3);
            define({{"move"}, {"shoot"}, {"apply_damage"}, {"sync"}, {"add_up"}});
            const std::unique_ptr<World> world = make_world(6'000);
            WorldGraphInstance           instance(m_allocator);
            ASSERT_TRUE(instance.initialize(*m_graph, *world));
            for (u32 step = 0; step < 5; ++step) {
                instance.run(m_jobs, ListKind::Tick, {});
            }

            const u64 sequence = memory::get_allocation_sequence();
            for (u32 step = 0; step < 50; ++step) {
                instance.run(m_jobs, ListKind::Tick, {});
            }

            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }

    } // namespace

} // namespace wmoge::runtime
