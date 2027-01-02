// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "ecs_test_utils.hpp"

#include <algorithm>
#include <random>

namespace wmoge::ecs {
    namespace {

        using namespace test;

        class WorldTest : public EcsTest {};

        TEST_F(WorldTest, StoresComponentsOfEntities) {
            World&       world  = make_world();
            const Entity entity = world.create();
            ASSERT_TRUE(entity);
            EXPECT_TRUE(world.contains(entity));
            EXPECT_EQ(world.find<Position>(entity), nullptr);

            world.add(entity, Position{1.0f, 2.0f});
            world.add<Velocity>(entity);
            world.add<Frozen>(entity);
            ASSERT_NE(world.find<Position>(entity), nullptr);
            EXPECT_EQ(world.find<Position>(entity)->y, 2.0f);
            EXPECT_EQ(world.find<Velocity>(entity)->x, 1.0f);
            EXPECT_TRUE(world.has<Frozen>(entity));

            world.edit<Position>(entity)->y = 5.0f;
            world.remove<Velocity>(entity);
            world.remove<Frozen>(entity);
            EXPECT_EQ(world.find<Position>(entity)->y, 5.0f);
            EXPECT_FALSE(world.has<Velocity>(entity));
            EXPECT_FALSE(world.has<Frozen>(entity));
            EXPECT_EQ(world.get_components(entity).count(), 1u);
        }

        TEST_F(WorldTest, DestroyedEntitiesAreGoneEvenIfTheirSlotIsReused) {
            World&       world = make_world();
            const Entity old   = world.create();
            world.add<Position>(old);
            world.destroy(old);
            const Entity fresh = world.create();
            world.add<Position>(fresh);
            EXPECT_EQ(fresh.get_index(), old.get_index());
            EXPECT_NE(fresh, old);
            EXPECT_FALSE(world.contains(old));
            EXPECT_EQ(world.find<Position>(old), nullptr);
            EXPECT_EQ(world.edit<Position>(old), nullptr);

            world.add<Velocity>(old);
            world.remove<Position>(old);
            world.destroy(old);
            EXPECT_TRUE(world.has<Position>(fresh));
            EXPECT_FALSE(world.has<Velocity>(fresh));
            EXPECT_EQ(world.get_entity_count(), 1u);
        }

        TEST_F(WorldTest, CompanionsFollowTheirComponent) {
            World&       world  = make_world();
            const Entity entity = world.create();
            world.add(entity, Mesh{3});
            EXPECT_TRUE(world.has<Instance>(entity));
            world.remove<Instance>(entity);
            EXPECT_TRUE(world.has<Instance>(entity));
            world.remove<Mesh>(entity);
            EXPECT_FALSE(world.has<Instance>(entity));

            world.add<Instance>(entity);
            world.remove<Mesh>(entity);
            EXPECT_TRUE(world.has<Instance>(entity));
        }

        TEST_F(WorldTest, KeepsComponentsAligned) {
            World&              world = make_world();
            std::vector<Entity> entities;
            for (u32 i = 0; i < 300; ++i) {
                entities.push_back(world.create());
                world.add<Position>(entities.back());
                world.add(entities.back(), Matrix{{static_cast<f32>(i)}});
            }

            for (u32 i = 0; i < 300; ++i) {
                const Matrix* matrix = world.find<Matrix>(entities[i]);
                ASSERT_EQ(reinterpret_cast<uptr>(matrix) % alignof(Matrix), 0u);
                ASSERT_EQ(matrix->values[0], static_cast<f32>(i));
            }
        }

        TEST_F(WorldTest, SurvivesRandomChanges) {
            struct Expected {
                Entity entity;
                i32    health       = 0;
                bool   has_position = false;
                bool   has_mesh     = false;
            };

            World&                world = make_world();
            const EntityGroup     group = world.create_group();
            std::vector<Expected> expected;
            std::mt19937          random(7);
            for (u32 step = 0; step < 30'000; ++step) {
                const u32 action = random() % 8;
                if (expected.empty() || action < 2) {
                    const Entity entity = world.create(random() % 2 ? group : EntityGroup{});
                    world.add(entity, Health{static_cast<i32>(step)});
                    expected.push_back({.entity = entity, .health = static_cast<i32>(step)});
                    continue;
                }

                const usize index = random() % expected.size();
                Expected&   item  = expected[index];
                switch (action) {
                    case 2:
                        world.destroy(item.entity);
                        item = expected.back();
                        expected.pop_back();
                        break;
                    case 3:
                        world.add(item.entity, Position{static_cast<f32>(item.health), 0.0f});
                        item.has_position = true;
                        break;
                    case 4:
                        world.remove<Position>(item.entity);
                        item.has_position = false;
                        break;
                    case 5:
                        world.add(item.entity, Mesh{static_cast<u64>(item.health)});
                        item.has_mesh = true;
                        break;
                    case 6:
                        world.remove<Mesh>(item.entity);
                        item.has_mesh = false;
                        break;
                    default:
                        world.set_group(item.entity, random() % 2 ? group : EntityGroup{});
                        break;
                }
            }

            ASSERT_EQ(world.get_entity_count(), expected.size());
            for (const Expected& item : expected) {
                ASSERT_EQ(world.find<Health>(item.entity)->value, item.health);
                ASSERT_EQ(world.has<Position>(item.entity), item.has_position);
                ASSERT_EQ(world.has<Mesh>(item.entity), item.has_mesh);
                ASSERT_EQ(world.has<Instance>(item.entity), item.has_mesh);
                if (item.has_position) {
                    ASSERT_EQ(world.find<Position>(item.entity)->x, static_cast<f32>(item.health));
                }
            }
        }

        TEST_F(WorldTest, ChangesOfManyEntitiesMatchAModel) {
            struct Expected {
                Entity      entity;
                f32         x        = 0.0f;
                u64         asset    = 0;
                bool        is_alive = true;
                EntityGroup group;
            };

            World&                world    = make_world();
            const EntityGroup     groups[] = {{}, world.create_group()};
            std::vector<Expected> expected;
            std::mt19937          random(11);
            for (u32 step = 1; step <= 600; ++step) {
                while (expected.size() < 3'000) {
                    const EntityGroup group  = groups[expected.size() / 700 % 2];
                    const Entity      entity = world.create(group);
                    world.add(entity, Health{static_cast<i32>(entity.get_index())});
                    expected.push_back({.entity = entity, .group = group});
                }

                // Neighbors, some of them in reverse or random order, twice, null or gone.
                const usize         first = random() % expected.size();
                const usize         count = (std::min)(usize{random() % 900}, expected.size() - first);
                std::vector<Entity> entities;
                for (usize i = first; i < first + count; ++i) {
                    entities.push_back(expected[i].entity);
                }

                if (random() % 4 == 0) {
                    std::reverse(entities.begin(), entities.end());
                } else if (random() % 4 == 0) {
                    std::shuffle(entities.begin(), entities.end(), random);
                }

                if (count > 10) {
                    entities[3] = Entity{};
                    entities[7] = entities[2];
                }

                const u32 action = random() % 9;
                for (Expected& item : expected) {
                    if (std::find(entities.begin(), entities.end(), item.entity) != entities.end()) {
                        item.x        = action < 3 ? static_cast<f32>(step) : action < 5 ? 0.0f : item.x;
                        item.asset    = action == 5 || action == 6 ? step : action == 7 ? 0 : item.asset;
                        item.is_alive = action != 8;
                    }
                }

                if (action < 3) {
                    world.add(entities, Position{static_cast<f32>(step), 0.0f});
                } else if (action < 5) {
                    world.remove<Position>(entities);
                } else if (action < 7) {
                    world.add(entities, Mesh{step});
                } else if (action == 7) {
                    world.remove<Mesh>(entities);
                } else {
                    world.destroy(entities);
                    world.destroy(entities);
                }

                if (step % 20 == 0 || action == 8) {
                    for (const Expected& item : expected) {
                        ASSERT_EQ(world.contains(item.entity), item.is_alive);
                        if (item.is_alive) {
                            const Position* const position = world.find<Position>(item.entity);
                            const Mesh* const     mesh     = world.find<Mesh>(item.entity);
                            ASSERT_EQ(
                                world.find<Health>(item.entity)->value,
                                static_cast<i32>(item.entity.get_index())
                            );
                            ASSERT_EQ(position ? position->x : 0.0f, item.x);
                            ASSERT_EQ(mesh ? mesh->asset : 0, item.asset);
                            ASSERT_EQ(world.has<Instance>(item.entity), mesh != nullptr);
                            ASSERT_EQ(world.get_group(item.entity), item.group);
                        }
                    }

                    std::erase_if(expected, [](const Expected& item) { return !item.is_alive; });
                    ASSERT_EQ(world.get_entity_count(), expected.size());
                }
            }

            world.destroy_group(groups[1]);
            EXPECT_EQ(
                world.get_entity_count(),
                std::count_if(expected.begin(), expected.end(), [](const Expected& item) {
                    return item.group.is_default();
                })
            );
        }

        TEST_F(WorldTest, ReportsAFullWorld) {
            World&              world = make_world({}, {}, 3);
            std::vector<Entity> entities;
            for (u32 i = 0; i < 3; ++i) {
                entities.push_back(world.create());
                ASSERT_TRUE(entities.back());
            }

            EXPECT_FALSE(world.create());
            EXPECT_FALSE(world.create());
            EXPECT_TRUE(has_log("no room for more than 3 entities"));
            world.destroy(entities[1]);
            EXPECT_TRUE(world.create());
            EXPECT_FALSE(world.create());
        }

        TEST_F(WorldTest, HandlesSeveralEntitiesAtOnce) {
            World&              world = make_world();
            std::vector<Entity> entities;
            for (u32 i = 0; i < 1'000; ++i) {
                entities.push_back(world.create());
            }

            world.add(entities, Position{4.0f, 0.0f});
            EXPECT_EQ(world.find<Position>(entities[999])->x, 4.0f);
            world.remove<Position>(entities);
            EXPECT_FALSE(world.has<Position>(entities[0]));
            world.destroy(entities);
            EXPECT_EQ(world.get_entity_count(), 0u);
            EXPECT_EQ(world.get_chunk_count(), 0u);
        }

        TEST_F(WorldTest, SupportsAccessByNumberAndRawMemory) {
            World&            world     = make_world();
            const ComponentId component = m_registry->find_component("test.position"_sid);
            ASSERT_NE(component, INVALID_COMPONENT);
            EXPECT_EQ(m_registry->get_component_info(component).size, sizeof(Position));
            EXPECT_EQ(m_registry->find_component("test.nothing"_sid), INVALID_COMPONENT);

            const Entity entity = world.create();
            const f32    value[2]{3.0f, 4.0f};
            world.add(entity, component, value);
            EXPECT_EQ(world.find<Position>(entity)->y, 4.0f);
            static_cast<f32*>(world.edit(entity, component))[1] = 6.0f;
            EXPECT_EQ(static_cast<const f32*>(world.find(entity, component))[1], 6.0f);
            world.add(entity, component, nullptr);
            EXPECT_EQ(world.find<Position>(entity)->y, 0.0f);
            world.remove(entity, component);
            EXPECT_EQ(world.find(entity, component), nullptr);
        }

        TEST_F(WorldTest, DestroysGroupsWithTheirEntities) {
            World&              world = make_world();
            const EntityGroup   group = world.create_group();
            std::vector<Entity> entities;
            for (u32 i = 0; i < 5'000; ++i) {
                entities.push_back(world.create(i % 2 ? group : EntityGroup{}));
                world.add<Position>(entities.back());
            }

            world.set_group(entities[1], {});
            EXPECT_TRUE(world.get_group(entities[1]).is_default());
            EXPECT_EQ(world.get_group(entities[3]), group);
            world.destroy_group(group);
            EXPECT_FALSE(world.contains(group));
            EXPECT_EQ(world.get_entity_count(), 2'501u);
            EXPECT_TRUE(world.contains(entities[0]));
            EXPECT_TRUE(world.contains(entities[1]));
            EXPECT_FALSE(world.contains(entities[3]));

            const EntityGroup next = world.create_group();
            EXPECT_NE(next, group);
            EXPECT_FALSE(world.contains(group));
        }

        TEST_F(WorldTest, OwnsItsWorldData) {
            define({});
            World first(*m_definition, {.allocator = *m_pages, .max_entities = 16});
            World second(*m_definition, {.allocator = *m_pages, .max_entities = 16});
            first.get_data<Counter>().value = 3;
            first.get_data<Journal>().values.push_back(5);
            EXPECT_EQ(second.get_data<Counter>().value, 0);
            EXPECT_TRUE(second.get_data<Journal>().values.empty());
        }

        class BatchTest : public EcsTest {
        protected:
            /** @brief Two blocks in which each entity of the first refers to one of the second. */
            void make_blocks(u32 count) {
                m_positions.clear();
                m_targets.clear();
                m_meshes.clear();
                for (u32 i = 0; i < count; ++i) {
                    m_positions.push_back({static_cast<f32>(i), 0.0f});
                    m_targets.push_back({Entity::from_hash(count + i + 1), i});
                    m_meshes.push_back({i % 3});
                }

                m_first_columns = {
                    {.component = "test.position"_sid, .values = std::as_bytes(Span<const Position>(m_positions))},
                    {
                        .component         = "test.target"_sid,
                        .values            = std::as_bytes(Span<const Target>(m_targets)),
                        .entity_references = ENTITY_OFFSETS,
                    },
                    {.component = "test.frozen"_sid},
                };
                m_second_columns = {
                    {
                        .component        = "test.mesh"_sid,
                        .values           = std::as_bytes(Span<const Mesh>(m_meshes)),
                        .asset_references = ASSET_OFFSETS,
                    },
                    {.component = "test.velocity"_sid},
                };
                m_blocks = {
                    {.entity_count = count, .columns = m_first_columns},
                    {.entity_count = count, .columns = m_second_columns},
                };
            }

            static constexpr u32 ENTITY_OFFSETS[] = {offsetof(Target, entity)};
            static constexpr u32 ASSET_OFFSETS[]  = {offsetof(Mesh, asset)};
            static constexpr u64 ASSETS[]         = {0x100000001, 0x100000002};

            std::vector<Position>     m_positions;
            std::vector<Target>       m_targets;
            std::vector<Mesh>         m_meshes;
            std::vector<EntityColumn> m_first_columns;
            std::vector<EntityColumn> m_second_columns;
            std::vector<EntityBlock>  m_blocks;
        };

        TEST_F(BatchTest, CommitsEntitiesWithResolvedReferences) {
            constexpr u32     COUNT = 3'000;
            World&            world = make_world();
            const EntityGroup group = world.create_group();
            make_blocks(COUNT);
            Result<EntityBatch> result = world.begin_batch({.blocks = m_blocks, .group = group});
            ASSERT_TRUE(result);
            EntityBatch&              batch = result.value();
            const std::vector<Entity> entities(batch.get_entities().begin(), batch.get_entities().end());
            ASSERT_EQ(entities.size(), 2 * COUNT);

            ASSERT_TRUE(batch.fill(1, ASSETS));
            ASSERT_TRUE(batch.fill(0));
            EXPECT_EQ(world.get_entity_count(), 0u);
            EXPECT_FALSE(world.contains(entities[0]));
            EXPECT_EQ(world.find<Position>(entities[0]), nullptr);

            world.commit(batch);
            EXPECT_FALSE(batch.is_open());
            EXPECT_EQ(world.get_entity_count(), 2 * COUNT);
            for (u32 i = 0; i < COUNT; ++i) {
                ASSERT_EQ(world.find<Position>(entities[i])->x, static_cast<f32>(i));
                ASSERT_EQ(world.find<Target>(entities[i])->entity, entities[COUNT + i]);
                ASSERT_EQ(world.find<Target>(entities[i])->weight, i);
                ASSERT_TRUE(world.has<Frozen>(entities[i]));
                ASSERT_EQ(world.find<Mesh>(entities[COUNT + i])->asset, i % 3 ? ASSETS[i % 3 - 1] : 0);
                ASSERT_EQ(world.find<Velocity>(entities[COUNT + i])->x, 1.0f);
                ASSERT_TRUE(world.has<Instance>(entities[COUNT + i]));
            }

            world.destroy_group(group);
            EXPECT_EQ(world.get_entity_count(), 0u);
            EXPECT_EQ(world.get_chunk_count(), 0u);
            EXPECT_EQ(m_pages->used(), 0u);
        }

        TEST_F(BatchTest, CommitsInSteps) {
            World&            world = make_world();
            const EntityGroup group = world.create_group();
            make_blocks(3'000);
            Result<EntityBatch> result = world.begin_batch({.blocks = m_blocks, .group = group});
            ASSERT_TRUE(result);
            EntityBatch& batch = result.value();
            ASSERT_TRUE(batch.fill(0));
            ASSERT_TRUE(batch.fill(1, Span<const u64>{ASSETS}));

            // Whole chunks are attached in the order of the entities.
            EXPECT_FALSE(world.commit(batch, 0));
            EXPECT_EQ(world.get_entity_count(), 0u);
            EXPECT_FALSE(world.commit(batch, 1));
            const u32 first = world.get_entity_count();
            EXPECT_EQ(world.get_chunk_count(), 1u);
            EXPECT_TRUE(world.contains(batch.get_entities()[first - 1]));
            EXPECT_FALSE(world.contains(batch.get_entities()[first]));

            // The attached part stays until its group is destroyed.
            world.cancel(batch);
            EXPECT_EQ(world.get_entity_count(), first);
            world.destroy_group(group);
            EXPECT_EQ(m_pages->used(), 0u);

            Result<EntityBatch> second = world.begin_batch({.blocks = m_blocks});
            ASSERT_TRUE(second);
            ASSERT_TRUE(second.value().fill(0));
            ASSERT_TRUE(second.value().fill(1, Span<const u64>{ASSETS}));
            u32 steps = 1;
            while (!world.commit(second.value(), 1'000)) {
                ++steps;
            }

            EXPECT_GE(steps, 5u);
            EXPECT_LE(steps, 6u);
            EXPECT_EQ(world.get_entity_count(), 6'000u);
        }

        TEST_F(BatchTest, CancellingReturnsEverything) {
            World& world = make_world({}, {}, 1'000);
            make_blocks(500);
            {
                Result<EntityBatch> batch = world.begin_batch({.blocks = m_blocks});
                ASSERT_TRUE(batch);
                EXPECT_FALSE(world.create());
                world.cancel(batch.value());
            }

            EXPECT_EQ(m_pages->used(), 0u);
            Result<EntityBatch> batch = world.begin_batch({.blocks = m_blocks});
            ASSERT_TRUE(batch);
            world.cancel(batch.value());
        }

        TEST_F(BatchTest, ReportsMissingSpaceAndInvalidBlocks) {
            World& world = make_world({}, {}, 999);
            make_blocks(500);
            EXPECT_EQ(world.begin_batch({.blocks = m_blocks}).status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(m_pages->used(), 0u);

            make_blocks(4);
            m_first_columns[0].component = "test.nothing"_sid;
            EXPECT_EQ(world.begin_batch({.blocks = m_blocks}).status(), StatusCode::InvalidArgument);
            make_blocks(4);
            m_blocks[0].entity_count = 5;
            EXPECT_EQ(world.begin_batch({.blocks = m_blocks}).status(), StatusCode::InvalidArgument);

            make_blocks(4);
            m_targets[2].entity       = Entity::from_hash(9);
            Result<EntityBatch> batch = world.begin_batch({.blocks = m_blocks});
            ASSERT_TRUE(batch);
            EXPECT_EQ(batch.value().fill(0), StatusCode::CorruptData);
            world.cancel(batch.value());
        }

        TEST_F(BatchTest, ReportsMissingMemory) {
            PageAllocator pages;
            ASSERT_TRUE(
                pages.initialize({.page_size = WORLD_PAGE_SIZE, .page_alignment = MAX_ALIGNMENT, .max_pages = 3})
            );
            define({});
            make_blocks(4'000);
            {
                World world(*m_definition, {.allocator = pages});
                EXPECT_EQ(world.begin_batch({.blocks = m_blocks}).status(), StatusCode::OutOfMemory);
                EXPECT_EQ(pages.used(), 0u);
                for (u32 i = 0; i < 3 * 2'040; ++i) {
                    static_cast<void>(world.create());
                }

                while (world.create()) {
                }

                EXPECT_TRUE(has_log("no memory for more entities"));
            }

            EXPECT_EQ(pages.used(), 0u);
        }

        TEST_F(BatchTest, InstantiatesPrefabs) {
            World& world = make_world();
            make_blocks(2);
            const EntityPrefab prefab{.blocks = m_blocks, .asset_handles = ASSETS};
            const Entity       first  = world.instantiate(prefab);
            const Entity       second = world.instantiate(prefab);
            ASSERT_TRUE(first && second);
            EXPECT_EQ(world.get_entity_count(), 8u);
            const Entity first_target  = world.find<Target>(first)->entity;
            const Entity second_target = world.find<Target>(second)->entity;
            EXPECT_NE(first_target, second_target);
            EXPECT_TRUE(world.has<Mesh>(first_target));
            EXPECT_TRUE(world.has<Mesh>(second_target));
        }

    } // namespace
} // namespace wmoge::ecs
