// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "world_test_utils.hpp"

#include <wmoge/world/light_group_names.hpp>

#include <wmoge/world/world_clock.hpp>

namespace wmoge::world_test {

    namespace {

        /** @brief Return all entities with a component. */
        template<typename T>
        [[nodiscard]] std::vector<ecs::Entity> find_all(const World& world, u32 max_entities = 16'384) {
            std::vector<ecs::Entity> entities;
            for (u32 index = 0; index < max_entities; ++index) {
                for (u32 generation = 1; generation < 4; ++generation) {
                    if (world.get_entities().has<T>(ecs::Entity(index, generation))) {
                        entities.emplace_back(index, generation);
                    }
                }
            }

            return entities;
        }

        TEST_F(WorldTest, LoadsTheSceneWithItsStartRegions) {
            start();
            World& world = create();
            EXPECT_EQ(world.get_status(), WorldStatus::Loading);
            ASSERT_TRUE(wait_until([&] { return world.get_status() != WorldStatus::Loading; }));
            ASSERT_EQ(world.get_status(), WorldStatus::Ready);
            EXPECT_EQ(world.get_region_state("lobby"_sid), RegionState::Active);
            EXPECT_EQ(world.get_region_state("basement"_sid), RegionState::Unloaded);

            const ecs::World& entities = world.get_entities();
            EXPECT_EQ(entities.get_entity_count(), 4u);
            const auto doors  = find_all<Door>(world);
            const auto meshes = find_all<Mesh>(world);
            ASSERT_EQ(doors.size(), 1u);
            ASSERT_EQ(meshes.size(), 1u);
            EXPECT_EQ(entities.find<world::Transform>(doors[0])->value.translation.x, 7.0f);
            EXPECT_EQ(ecs::Entity::from_hash(entities.find<Door>(doors[0])->panel.handle().hash()), meshes[0]);
            EXPECT_EQ(entities.find<world::Transform>(meshes[0])->value.translation, (Vec3{7.0f, 1.0f, 0.0f}));
            EXPECT_EQ(m_assets->get_data(entities.find<Mesh>(meshes[0])->mesh.handle()).value, 20u);

            const auto& lights = entities.get_data<LightGroupNames>();
            EXPECT_EQ(lights.groups.size(), 2u);
            EXPECT_EQ(lights.find("exits"_sid), 2u);
            EXPECT_EQ(lights.find("kitchen"_sid), 0u);

            // Only the region is a group of its own.
            EXPECT_FALSE(entities.get_group(doors[0]).is_default());
            tick(world);
            EXPECT_EQ(get_journal(world).activated, std::vector{"lobby"_sid});
        }

        TEST_F(WorldTest, KeepsWorldsApart) {
            start();
            World&            first  = create();
            const WorldHandle handle = m_last_world;
            World&            second = create();
            ASSERT_TRUE(wait_until([&] {
                return first.get_status() == WorldStatus::Ready && second.get_status() == WorldStatus::Ready;
            }));

            ASSERT_TRUE(first.request_region("basement"_sid, RegionState::Active, "test"_sid));
            ASSERT_TRUE(wait_for(first, "basement"_sid, RegionState::Active));
            EXPECT_EQ(second.get_region_state("basement"_sid), RegionState::Unloaded);
            EXPECT_EQ(first.get_entities().get_entity_count(), 104u);
            EXPECT_EQ(second.get_entities().get_entity_count(), 4u);

            tick(first);
            const auto timers = find_all<Timer>(second);
            ASSERT_EQ(timers.size(), 2u);
            EXPECT_EQ(find_all<Timer>(first), timers);
            EXPECT_NE(
                first.get_entities().find<Timer>(timers[0])->value,
                second.get_entities().find<Timer>(timers[0])->value
            );

            m_worlds->destroy(handle);
            EXPECT_EQ(m_worlds->find(handle), nullptr);
            ASSERT_TRUE(second.request_region("basement"_sid, RegionState::Active, "test"_sid));
            EXPECT_TRUE(wait_for(second, "basement"_sid, RegionState::Active));
        }

        TEST_F(WorldTest, CanBeDestroyedWhileLoading) {
            start({.max_worlds = 2});
            World& other = create();
            for (u32 frames = 0; frames < 60; ++frames) {
                World& world = create();
                ASSERT_TRUE(world.request_region("attic"_sid, RegionState::Active, "test"_sid));
                EXPECT_FALSE(m_worlds->create({.definition = *m_definition}));
                for (u32 i = 0; i < frames; ++i) {
                    update();
                }

                m_worlds->destroy(m_last_world);
            }

            EXPECT_TRUE(wait_until([&] { return other.get_status() == WorldStatus::Ready; }));

            // Shutting down with a world that loads is safe as well.
            static_cast<void>(create());
            update();
        }

        TEST_F(WorldTest, CanBeEmptyOrFail) {
            start();
            const Result<WorldHandle> empty = m_worlds->create({.definition = *m_definition});
            ASSERT_TRUE(empty);
            EXPECT_EQ(m_worlds->get(empty.value()).get_status(), WorldStatus::Ready);
            EXPECT_EQ(
                m_worlds->get(empty.value()).request_region("lobby"_sid, RegionState::Active, "test"_sid),
                StatusCode::NotFound
            );
            update();

            // An unknown asset, and one that is not a scene.
            for (const char* const name : {"nothing", "door"}) {
                const Result<WorldHandle> handle = m_worlds->create(
                    {.definition = *m_definition, .scene = m_assets->find(StringId::from_string(name))}
                );
                ASSERT_TRUE(handle);
                World& world = m_worlds->get(handle.value());
                EXPECT_TRUE(wait_until([&] { return world.get_status() == WorldStatus::Failed; })) << name;
                char buffer[256];
                EXPECT_NE(world.format_failure({}, buffer), "") << name;
            }
        }

        TEST(WorldClockTest, StopsAndChangesSpeed) {
            WorldClock     clock;
            const TickDesc ticks{.length = 0.25, .max_per_frame = 4};
            WorldStep      step = clock.advance(0.625, ticks);
            EXPECT_EQ(step.delta_time, 0.625f);
            EXPECT_EQ(step.tick_count, 2u);
            EXPECT_EQ(clock.get_remaining_time(), 0.125);
            clock.set_time_scale(0.5f);
            step = clock.advance(0.25, ticks);
            EXPECT_EQ(step.delta_time, 0.125f);
            EXPECT_EQ(step.tick_count, 1u);
            EXPECT_EQ(step.first_tick, 2u);
            clock.set_paused(true);
            step = clock.advance(1.0, ticks);
            EXPECT_EQ(step.delta_time, 0.0f);
            EXPECT_EQ(step.tick_count, 0u);
            EXPECT_EQ(clock.get_time(), 0.75);

            // A stall is cut to the largest number of steps.
            clock.set_paused(false);
            clock.set_time_scale(1.0f);
            step = clock.advance(10.0, ticks);
            EXPECT_EQ(step.delta_time, 1.0f);
            EXPECT_EQ(step.tick_count, 4u);
            EXPECT_EQ(step.dropped_time, 9.0f);
            EXPECT_EQ(clock.get_tick_count(), 7u);
        }

    } // namespace

} // namespace wmoge::world_test
