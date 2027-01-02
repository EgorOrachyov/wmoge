// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "world_test_utils.hpp"

namespace wmoge::world_test {

    namespace {

        class SpawnTest : public WorldTest {
        protected:
            void SetUp() override {
                WorldTest::SetUp();
                start();
                m_group = std::make_unique<asset::AssetGroup>(*m_assets);
                ASSERT_TRUE(m_group->add("door"_sid));
                ASSERT_TRUE(m_group->request());
                World& world = create();
                ASSERT_TRUE(wait_until([&] {
                    return world.get_status() == WorldStatus::Ready && m_group->get_state() == asset::AssetState::Ready;
                }));
                m_world = &world;
                m_base  = world.get_entities().get_entity_count();
                m_door  = m_assets->get_handle<Prefab>(m_assets->find("door"_sid));
                ASSERT_TRUE(m_door);
            }

            void TearDown() override {
                m_group.reset();
                WorldTest::TearDown();
            }

            [[nodiscard]] u32 count() const { return m_world->get_entities().get_entity_count() - m_base; }

            /** @brief Run a function inside a system. */
            void act(std::function<void(ecs::Context&)> action) {
                get_journal(*m_world).action = std::move(action);
                tick(*m_world);
            }

            /** @brief Spawn a door near an entity and return its root. */
            ecs::Entity spawn_door(ecs::Entity same_region_as = {}) {
                ecs::Entity root;
                act([&](ecs::Context& context) {
                    SpawnDesc desc{.same_region_as = same_region_as};
                    desc.transform.translation.x = 3.0f;
                    root                         = world::spawn(context, m_door, desc);
                    context.commands().add(root, Timer{100});
                });
                return root;
            }

            std::unique_ptr<asset::AssetGroup> m_group;
            World*                             m_world = nullptr;
            Handle<Prefab>                     m_door;
            u32                                m_base = 0;
        };

        TEST_F(SpawnTest, CreatesAConfiguredCopy) {
            const ecs::Entity root     = spawn_door();
            const ecs::World& entities = m_world->get_entities();
            ASSERT_TRUE(entities.contains(root));
            EXPECT_EQ(count(), 3u);
            EXPECT_TRUE(entities.get_group(root).is_default());
            EXPECT_EQ(entities.find<world::Transform>(root)->value.translation.x, 3.0f);
            EXPECT_EQ(entities.find<Timer>(root)->value, 100u);
            const auto panel = ecs::Entity::from_hash(entities.find<Door>(root)->panel.handle().hash());
            ASSERT_TRUE(entities.has<Mesh>(panel));
            EXPECT_EQ(ecs::Entity::from_hash(entities.find<Parent>(panel)->entity.handle().hash()), root);
            EXPECT_EQ(m_assets->get_data(entities.find<Mesh>(panel)->mesh.handle()).value, 20u);

            act([&](ecs::Context& context) {
                world::Transform transforms[5];
                transforms[4].value.translation.x = 9.0f;
                world::spawn(context, m_door, Span<const world::Transform>(transforms));
            });
            EXPECT_EQ(count(), 18u);
        }

        TEST_F(SpawnTest, FollowsTheRegionOfAnEntity) {
            ASSERT_TRUE(m_world->request_region("basement"_sid, RegionState::Active, "test"_sid));
            ASSERT_TRUE(wait_for(*m_world, "basement"_sid, RegionState::Active));
            const ecs::Entity spawner = [&] {
                for (u32 index = 0;; ++index) {
                    const ecs::Entity       entity(index, 1);
                    const world::Transform* transform = m_world->get_entities().find<world::Transform>(entity);
                    if (transform && transform->value.translation.x == 50.0f) {
                        return entity;
                    }
                }
            }();
            const ecs::Entity near = spawn_door(spawner);
            const ecs::Entity far  = spawn_door();
            ASSERT_TRUE(m_world->get_entities().contains(near));
            EXPECT_EQ(m_world->get_entities().get_group(near), m_world->get_entities().get_group(spawner));

            // Commands after the last `sync` are applied before the region is removed.
            EXPECT_EQ(count(), 106u);
            ASSERT_TRUE(m_world->release_region("basement"_sid, "test"_sid));
            update();
            EXPECT_FALSE(m_world->get_entities().contains(near));
            EXPECT_TRUE(m_world->get_entities().contains(far));
            EXPECT_EQ(count(), 3u);

            // The spawner is gone.
            EXPECT_FALSE(spawn_door(spawner));
            EXPECT_EQ(count(), 3u);
        }

        TEST_F(SpawnTest, NeedsALoadedPrefab) {
            EXPECT_FALSE([&] {
                ecs::Entity root;
                act([&](ecs::Context& context) { root = world::spawn(context, Handle<Prefab>{}, SpawnDesc{}); });
                return root;
            }());
            EXPECT_EQ(count(), 0u);
            log::flush();
            EXPECT_NE(m_sink.text.find("the prefab is not loaded"), std::string::npos);
        }

        TEST_F(SpawnTest, DestroysChildrenWithTheirParent) {
            const ecs::Entity root = spawn_door();
            ASSERT_EQ(count(), 3u);
            act([&](ecs::Context& context) { context.commands().destroy(root); });
            EXPECT_EQ(count(), 0u);

            // A child can be destroyed alone, which takes its own children with it.
            const ecs::Entity second = spawn_door();
            const auto        panel =
                ecs::Entity::from_hash(m_world->get_entities().find<Door>(second)->panel.handle().hash());
            act([&](ecs::Context& context) { context.commands().destroy(panel); });
            EXPECT_EQ(count(), 1u);
        }

        /** @brief The hall holds a spawner, which alone refers to its prefab. */
        class SpawnerTest : public WorldTest {
        protected:
            void write_project() override {
                WorldTest::write_project();
                write_scene_file(
                    SceneFileKind::Prefab,
                    "barrel.wgprefab",
                    3,
                    "  nodes:\n    - { id: 1, components: { wmoge.world_test.Timer: { value: 70 } } }\n"
                );
                write_scene_file(
                    SceneFileKind::Region,
                    "scenes/hospital/hall.wgregion",
                    14,
                    "  nodes:\n    - { id: 1, components: { wmoge.world_test.Spawner: { prefab: " + id_text(3)
                        + ", area: { min: [-1, 0, -2], max: [1, 2, 3] } } } }\n"
                );
            }
        };

        TEST_F(SpawnerTest, ComponentsUseTypesOfOtherModules) {
            start();
            World& world = create();
            ASSERT_TRUE(world.request_region("hall"_sid, RegionState::Active, "test"_sid));
            ASSERT_TRUE(wait_for(world, "hall"_sid, RegionState::Active));
            const Spawner* spawner = nullptr;
            for (u32 index = 0; index < 100 && !spawner; ++index) {
                spawner = world.get_entities().find<Spawner>(ecs::Entity(index, 1));
            }

            ASSERT_TRUE(spawner);
            EXPECT_EQ(spawner->area.min.z, -2.0f);
            EXPECT_EQ(spawner->area.max.z, 3.0f);

            // The region loaded the prefab, although no root names it.
            const Handle<Prefab> prefab = spawner->prefab.handle();
            ecs::Entity          barrel;
            get_journal(world).action = [&](ecs::Context& context) {
                barrel = world::spawn(context, prefab, SpawnDesc{});
            };
            tick(world);
            ASSERT_TRUE(world.get_entities().contains(barrel));
            EXPECT_EQ(world.get_entities().find<Timer>(barrel)->value, 70u);
        }

    } // namespace

} // namespace wmoge::world_test
