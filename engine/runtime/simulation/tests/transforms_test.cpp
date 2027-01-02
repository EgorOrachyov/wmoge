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
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/runtime/world_graph.hpp>
#include <wmoge/simulation/simulation_systems.hpp>
#include <wmoge/simulation/transforms.hpp>
#include <wmoge/world/entity_reference.hpp>
#include <wmoge/world/world_clock.hpp>
#include <wmoge/world/world_systems.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

namespace wmoge::simulation {

    namespace {

        using ecs::Entity;
        using ecs::ListKind;

        /** @brief Speed along the x axis in meters per second. */
        struct TickSpeed {
            static constexpr StringView NAME = "test.tick_speed";

            f32 value = 0.0f;
        };

        struct LogicSpeed {
            static constexpr StringView NAME = "test.logic_speed";

            f32 value = 0.0f;
        };

        /** @brief Counts placements that changed since the previous frame. */
        struct Changes {
            static constexpr StringView NAME = "test.changes";

            u32 exact = 0;
            u32 drawn = 0;
        };

        template<typename Speed>
        void move(ecs::Context& context, ecs::Query<ecs::Write<world::Transform>, ecs::Read<Speed>> query) {
            query.each([&](ecs::Mut<world::Transform> transform, const Speed& speed) {
                transform.edit().value.translation.x += speed.value * context.delta_time;
            });
        }

        void count_exact(
            ecs::Context&,
            ecs::Query<ecs::Changed<world::Transform>, ecs::With<world::Transform>, ecs::WriteWorld<Changes>> query
        ) {
            query.each([&](Entity) { ++query.write_data<Changes>().exact; });
        }

        void count_drawn(
            ecs::Context&,
            ecs::Query<ecs::Changed<DrawTransform>, ecs::With<DrawTransform>, ecs::WriteWorld<Changes>> query
        ) {
            query.each([&](Entity) { ++query.write_data<Changes>().drawn; });
        }

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        /** @brief Runs the standard lists with objects that move in `logic` or in ticks. */
        class TransformsTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                m_pages = std::make_unique<PageAllocator>();
                ASSERT_TRUE(m_pages->initialize({
                    .page_size      = ecs::WORLD_PAGE_SIZE,
                    .page_alignment = ecs::MAX_ALIGNMENT,
                    .max_pages      = 8'192,
                }));
                m_registry = std::make_unique<ecs::Registry>(m_allocator);
                // Companions can be declared before their components.
                simulation::register_types(*m_registry);
                world::register_types(*m_registry);
                m_registry->add_component<TickSpeed>({.companions = {ecs::component<DrawTransform>()}});
                m_registry->add_component<LogicSpeed>();
                m_registry->add_world_data<Changes>();
                m_registry->add("move_in_logic"_sid, &move<LogicSpeed>);
                m_registry->add("move_in_ticks"_sid, &move<TickSpeed>);
                m_registry->add("count_exact"_sid, &count_exact, {.parallel = ecs::Parallel::Single});
                m_registry->add("count_drawn"_sid, &count_drawn, {.parallel = ecs::Parallel::Single});
                constexpr ecs::SystemEntry LOGIC[] = {
                    {.name = "expire_lifetimes"},
                    {.name = "move_in_logic"},
                    {.name = "sync"},
                    {.name = "destroy_orphans"},
                    {.name = "sync"},
                    {.name = "update_transforms"},
                };
                constexpr ecs::SystemEntry TICK[]  = {{.name = "store_transforms"}, {.name = "move_in_ticks"}};
                constexpr ecs::SystemEntry FRAME[] = {
                    {.name = "interpolate_transforms"},
                    {.name = "attach_draw_transforms"},
                    {.name = "count_exact"},
                    {.name = "count_drawn"},
                };
                Result<ecs::WorldDefinition> definition =
                    ecs::create_definition(*m_registry, {.name = "test", .logic = LOGIC, .tick = TICK, .frame = FRAME});
                ASSERT_TRUE(definition);
                m_definition = std::make_unique<ecs::WorldDefinition>(std::move(definition).value());
                m_world      = make_world();
            }

            void TearDown() override {
                m_world.reset();
                m_definition.reset();
                m_registry.reset();
                m_pages.reset();
                log::shutdown();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            [[nodiscard]] std::unique_ptr<ecs::World> make_world() {
                return std::make_unique<ecs::World>(
                    *m_definition,
                    ecs::WorldDesc{.allocator = *m_pages, .max_entities = 32'768}
                );
            }

            /** @brief Run the lists of one frame like the runtime. */
            void run_frame(f64 seconds, const std::function<void(ListKind, const ecs::Step&)>& run_list = {}) {
                const world::TickDesc  ticks;
                const world::WorldStep step           = m_clock.advance(seconds, ticks);
                m_world->get_data<Changes>()          = {};
                m_world->get_data<world::WorldTime>() = {
                    .time          = m_clock.get_time(),
                    .tick_fraction = static_cast<f32>(m_clock.get_remaining_time() / ticks.length),
                };
                const auto run = [&](ListKind list, const ecs::Step& list_step) {
                    if (run_list) {
                        run_list(list, list_step);
                    } else {
                        ecs::run(*m_world, list, list_step);
                    }
                };
                run(ListKind::Logic, {.delta_time = step.delta_time});
                for (u32 i = 0; i < step.tick_count; ++i) {
                    run(ListKind::Tick, {.delta_time = static_cast<f32>(ticks.length), .tick = step.first_tick + i});
                }

                run(ListKind::Frame, {.delta_time = step.delta_time});
            }

            static Entity add_object(ecs::World& world, f32 x) {
                const Entity entity = world.create();
                world.add(entity, world::Transform{.value = {.translation = {x, 0.0f, 0.0f}}});
                return entity;
            }

            static Entity add_child(ecs::World& world, Entity parent, const wmoge::Transform& local) {
                const Entity entity = world.create();
                world.add<world::Transform>(entity);
                world.add(entity, world::Parent{.entity = world::to_reference(parent), .local = local});
                return entity;
            }

            [[nodiscard]] const wmoge::Transform& get_exact(Entity entity) const {
                return m_world->find<world::Transform>(entity)->value;
            }

            [[nodiscard]] const wmoge::Transform& get_drawn(Entity entity) const {
                return m_world->find<DrawTransform>(entity)->value;
            }

            SystemAllocator                       m_allocator{0};
            SilentSink                            m_sink;
            std::unique_ptr<PageAllocator>        m_pages;
            std::unique_ptr<ecs::Registry>        m_registry;
            std::unique_ptr<ecs::WorldDefinition> m_definition;
            std::unique_ptr<ecs::World>           m_world;
            world::WorldClock                     m_clock;
            u64                                   m_sequence = 0;
        };

        constexpr f64 TICK = 1.0 / 60.0;

        TEST_F(TransformsTest, LifetimesEndWithTheirChildren) {
            const Entity parent = add_object(*m_world, 0.0f);
            const Entity child  = add_child(*m_world, parent, {});
            m_world->add(parent, Lifetime{.remaining = 0.045f});
            run_frame(TICK);
            run_frame(TICK);
            EXPECT_TRUE(m_world->contains(parent));
            run_frame(TICK);
            EXPECT_FALSE(m_world->contains(parent));
            EXPECT_FALSE(m_world->contains(child));
        }

        TEST_F(TransformsTest, ChildrenFollowThroughSeveralLevels) {
            const Entity parent = add_object(*m_world, 1.0f);
            m_world->edit<world::Transform>(parent)->value.rotation =
                math::from_axis_angle({0, 1, 0}, math::to_radians(90.0f));
            const Entity child      = add_child(*m_world, parent, {.translation = {2, 0, 0}, .scale = {2, 2, 2}});
            const Entity grandchild = add_child(*m_world, child, {.translation = {0, 3, 0}});
            run_frame(TICK);
            EXPECT_TRUE(math::is_near(get_exact(child).translation, Vec3(1, 0, -2), 1e-5f));
            EXPECT_TRUE(math::is_near(get_exact(grandchild).translation, Vec3(1, 6, -2), 1e-5f));
            EXPECT_TRUE(math::is_near(get_exact(grandchild).scale, Vec3(2), 1e-5f));
            EXPECT_EQ(get_drawn(grandchild), get_exact(grandchild));

            m_world->add(parent, LogicSpeed{.value = 60.0f});
            run_frame(TICK);
            EXPECT_TRUE(math::is_near(get_exact(grandchild).translation, Vec3(2, 6, -2), 1e-4f));

            // Nothing counts as changed while everything stands still.
            m_world->remove<LogicSpeed>(parent);
            run_frame(TICK);
            run_frame(TICK);
            EXPECT_EQ(m_world->get_data<Changes>().exact, 0u);
            EXPECT_EQ(m_world->get_data<Changes>().drawn, 0u);

            m_world->edit<world::Parent>(grandchild)->local.translation.y = 4.0f;
            run_frame(TICK);
            EXPECT_TRUE(math::is_near(get_exact(grandchild).translation, Vec3(2, 8, -2), 1e-4f));
            EXPECT_EQ(m_world->get_data<Changes>().exact, 1u);
        }

        TEST_F(TransformsTest, ParentsInACircleDoNotHang) {
            const Entity first                          = add_child(*m_world, {}, {});
            const Entity second                         = add_child(*m_world, first, {});
            m_world->edit<world::Parent>(first)->entity = world::to_reference(second);
            run_frame(TICK);
            EXPECT_TRUE(m_world->contains(first));
        }

        TEST_F(TransformsTest, DrawsBetweenTicks) {
            const Entity body  = add_object(*m_world, 5.0f);
            const Entity child = add_child(*m_world, body, {.translation = {0, 1, 0}});
            m_world->add(body, TickSpeed{.value = 6.0f});

            f32 previous = 5.0f;
            f64 time     = 0.0;
            for (u32 frame = 0; frame < 300; ++frame) {
                run_frame(1.0 / 144.0);
                time += 1.0 / 144.0;
                const f32 drawn = get_drawn(body).translation.x;
                if (time > 2.0 * TICK) {
                    // One tick late, and the same step in every frame.
                    EXPECT_NEAR(drawn, 5.0 + 6.0 * (time - TICK), 1e-3) << frame;
                    EXPECT_NEAR(drawn - previous, 6.0 / 144.0, 1e-3) << frame;
                }

                EXPECT_EQ(get_drawn(child).translation, Vec3(drawn, 1, 0));
                previous = drawn;
            }

            // The exact placement only follows the ticks.
            f32 expected = 5.0f;
            for (u64 i = 0; i < m_clock.get_tick_count(); ++i) {
                expected += 6.0f * static_cast<f32>(TICK);
            }

            EXPECT_EQ(get_exact(body).translation.x, expected);

            // A frame later, the exact placement of the child follows too.
            const f32 before = get_exact(body).translation.x;
            run_frame(0.0);
            EXPECT_EQ(get_exact(child).translation.x, before);
        }

        TEST_F(TransformsTest, NewAndTeleportedObjectsDoNotSlide) {
            const Entity body = add_object(*m_world, 100.0f);
            m_world->add<TickSpeed>(body);
            run_frame(TICK * 0.5);
            EXPECT_EQ(get_drawn(body).translation.x, 100.0f);

            const Entity child = add_child(*m_world, body, {.translation = {1, 0, 0}});
            run_frame(TICK);
            EXPECT_EQ(get_drawn(child).translation.x, 101.0f);

            for (const f64 seconds : {TICK * 0.25, TICK, TICK * 2.0}) {
                const f32 target = get_exact(body).translation.x + 50.0f;
                teleport(
                    *m_world->edit<world::Transform>(body),
                    *m_world->edit<DrawTransform>(body),
                    {.translation = {target, 0, 0}}
                );
                run_frame(seconds);
                EXPECT_EQ(get_drawn(body).translation.x, target);
                EXPECT_EQ(get_drawn(child).translation.x, target + 1.0f);
            }
        }

        TEST_F(TransformsTest, ThreadsMatchTheSerialResult) {
            jobs::JobSystem     workers;
            jobs::JobSystemDesc desc;
            desc.frame_worker_count      = 4;
            desc.background_worker_count = 1;
            ASSERT_TRUE(workers.initialize(desc));
            runtime::WorldGraph graph(m_allocator);
            ASSERT_TRUE(graph.initialize(*m_definition));

            const auto fill = [](ecs::World& world) {
                std::vector<Entity> entities;
                for (u32 i = 0; i < 3'000; ++i) {
                    const Entity body = add_object(world, static_cast<f32>(i));
                    world.add(body, TickSpeed{.value = static_cast<f32>(i % 7)});
                    const Entity child = add_child(world, body, {.translation = {0, static_cast<f32>(i % 5), 0}});
                    entities.insert(entities.end(), {body, child, add_child(world, child, {.translation = {1, 2, 3}})});
                    if (i % 10 == 0) {
                        world.add(body, Lifetime{.remaining = static_cast<f32>(i) * 1e-4f});
                    }
                }

                return entities;
            };
            const std::vector<Entity>   entities = fill(*m_world);
            std::unique_ptr<ecs::World> other    = make_world();
            ASSERT_EQ(fill(*other), entities);
            runtime::WorldGraphInstance instance(m_allocator);
            ASSERT_TRUE(instance.initialize(graph, *other));
            for (u32 frame = 0; frame < 40; ++frame) {
                run_frame(0.01);
            }

            std::swap(m_world, other);
            m_clock = {};
            for (u32 frame = 0; frame < 40; ++frame) {
                run_frame(0.01, [&](ListKind list, const ecs::Step& step) { instance.run(workers, list, step); });
            }

            EXPECT_LT(m_world->get_entity_count(), entities.size());
            for (const Entity entity : entities) {
                ASSERT_EQ(m_world->contains(entity), other->contains(entity));
                if (m_world->contains(entity)) {
                    ASSERT_EQ(get_exact(entity), other->find<world::Transform>(entity)->value);
                    ASSERT_EQ(get_drawn(entity), other->find<DrawTransform>(entity)->value);
                }
            }

            workers.shutdown();
        }

        TEST_F(TransformsTest, DISABLED_Measure) {
            constexpr u32 FRAMES  = 200;
            const auto    measure = [&](const char* name) {
                for (u32 i = 0; i < 20; ++i) {
                    run_frame(TICK);
                }

                f64 times[3] = {};
                for (u32 i = 0; i < FRAMES; ++i) {
                    run_frame(TICK, [&](ListKind list, const ecs::Step& step) {
                        const auto begin = std::chrono::steady_clock::now();
                        ecs::run(*m_world, list, step);
                        times[static_cast<usize>(list)] +=
                            std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - begin).count();
                    });
                }

                std::printf(
                    "%-28s logic %.3f ms, tick %.3f ms, frame %.3f ms\n",
                    name,
                    times[0] / FRAMES,
                    times[1] / FRAMES,
                    times[2] / FRAMES
                );
            };
            for (u32 i = 0; i < 20'000; ++i) {
                add_object(*m_world, static_cast<f32>(i));
            }

            measure("20,000 static objects");
            m_world = make_world();
            for (u32 i = 0; i < 1'000; ++i) {
                const Entity body = add_object(*m_world, static_cast<f32>(i));
                m_world->add(body, TickSpeed{.value = 1.0f});
                for (u32 child = 0; child < 10; ++child) {
                    add_child(*m_world, body, {.translation = {0, static_cast<f32>(child), 0}});
                }
            }

            measure("10,000 moving children");
        }

    } // namespace

} // namespace wmoge::simulation
