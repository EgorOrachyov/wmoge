// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "ecs_test_utils.hpp"

#include <wmoge/core/memory/scratch_allocator.hpp>

#include <algorithm>
#include <atomic>
#include <thread>

namespace wmoge::ecs {
    namespace {

        using namespace test;

        // Undeclared access must not compile.
        template<typename Q, typename T>
        concept CanFind = requires(const Q& query) { query.template find<T>(Entity{}); };
        template<typename Q, typename T>
        concept CanEdit = requires(const Q& query) { query.template edit<T>(Entity{}); };
        template<typename Q, typename T>
        concept CanReadData = requires(const Q& query) { query.template read_data<T>(); };
        template<typename Q, typename T>
        concept CanWriteData = requires(const Q& query) { query.template write_data<T>(); };
        template<typename Q, typename M>
        concept CanSend = requires(const Q& query) { query.send(Entity{}, M{}); };
        template<typename V, typename T>
        concept CanWriteChunk = requires(const V& view) { view.template write<T>(); };
        template<typename V, typename T>
        concept CanReadChunk = requires(const V& view) { view.template read<T>(); };

        using Narrow = Query<Read<Position>, Write<Velocity>>;
        using Wide =
            Query<ReadAny<Position>, WriteAny<Velocity>, ReadWorld<Counter>, WriteWorld<Journal>, Send<Damage>>;
        static_assert(!CanFind<Narrow, Position> && !CanEdit<Narrow, Velocity>);
        static_assert(!CanReadData<Narrow, Counter> && !CanSend<Narrow, Damage>);
        static_assert(CanFind<Wide, Position> && !CanEdit<Wide, Position>);
        static_assert(CanFind<Wide, Velocity> && CanEdit<Wide, Velocity>);
        static_assert(CanReadData<Wide, Counter> && !CanWriteData<Wide, Counter> && CanWriteData<Wide, Journal>);
        static_assert(CanSend<Wide, Damage> && !CanSend<Wide, Unheard>);
        using View = ChunkView<Read<Position>, Write<Velocity>>;
        static_assert(CanReadChunk<View, Position> && !CanWriteChunk<View, Position>);
        static_assert(CanWriteChunk<View, Velocity> && !CanReadChunk<View, Health>);

        void move(Context& context, Query<Read<Velocity>, Write<Position>, Without<Frozen>> query) {
            query.each([&](const Velocity& velocity, Position& position) {
                position.x += velocity.x * context.delta_time;
            });
        }

        void move_chunks(Context& context, Query<Read<Velocity>, Write<Position>, Without<Frozen>> query) {
            for (const auto chunk : query.chunks()) {
                const Span<const Velocity> velocities = chunk.read<Velocity>();
                const Span<Position>       positions  = chunk.write<Position>();
                ASSERT_EQ(velocities.size(), chunk.size());
                ASSERT_EQ(chunk.get_entities().size(), chunk.size());
                for (usize i = 0; i < chunk.size(); ++i) {
                    positions[i].x += velocities[i].x * context.delta_time;
                }
            }
        }

        void heal(Context&, Query<Write<Health>, Optional<Read<Position>>, Optional<Write<Velocity>>> query) {
            query.each([](Entity entity, Mut<Health> health, const Position* position, Velocity* velocity) {
                ASSERT_TRUE(entity);
                health.edit().value += position ? 10 : 1;
                if (velocity) {
                    velocity->y = 9.0f;
                }
            });
        }

        void count_tick(Context& context, Query<WriteWorld<Counter>> query) {
            query.write_data<Counter>().value += static_cast<i32>(context.tick);
        }

        void journal_changes(Context&, Query<Changed<Health>, Read<Health>, WriteWorld<Journal>> query) {
            query.each([&](const Health& health) { query.write_data<Journal>().values.push_back(health.value); });
        }

        void journal_moves(Context&, Query<Changed<Position>, Read<Position>, WriteWorld<Journal>> query) {
            query.each([&](const Position& position) {
                query.write_data<Journal>().values.push_back(static_cast<i32>(position.x));
            });
        }

        void hurt_weak(Context&, Query<Write<Health>> query) {
            query.each([](Mut<Health> health) {
                if (health->value < 10) {
                    --health.edit().value;
                }
            });
        }

        void hurt_plain(Context&, Query<Write<Health>> query) {
            query.each([](Health& health) { --health.value; });
        }

        void follow(Context&, Query<Read<Target>, Write<Velocity>, ReadAny<Position>> query) {
            query.each([&](const Target& target, Velocity& velocity) {
                const Position* position = query.find<Position>(target.entity);
                velocity.x               = position ? position->x : -1.0f;
            });
        }

        void push_targets(Context&, Query<Read<Target>, WriteAny<Position>> query) {
            query.each([&](const Target& target) {
                if (Position* position = query.edit<Position>(target.entity)) {
                    position->x += 1.0f;
                }
            });
        }

        class SystemTest : public EcsTest {
        protected:
            void SetUp() override {
                EcsTest::SetUp();
                m_registry->add("move"_sid, &move);
                m_registry->add("move_chunks"_sid, &move_chunks);
                m_registry->add("heal"_sid, &heal);
                m_registry->add("count_tick"_sid, &count_tick);
                m_registry->add("journal_changes"_sid, &journal_changes, {.parallel = Parallel::Single});
                m_registry->add("journal_moves"_sid, &journal_moves, {.parallel = Parallel::Single});
                m_registry->add("hurt_weak"_sid, &hurt_weak);
                m_registry->add("hurt_plain"_sid, &hurt_plain);
                m_registry->add("follow"_sid, &follow);
                m_registry->add("push_targets"_sid, &push_targets, {.parallel = Parallel::Single});
            }

            void tick(World& world, u64 number = 0) {
                run(world, ListKind::Tick, {.delta_time = 0.5f, .tick = number});
            }

            /** @brief Return the journal in ascending order and clear it. */
            [[nodiscard]] static std::vector<i32> take_journal(World& world) {
                Array<i32>&      values = world.get_data<Journal>().values;
                std::vector<i32> result(values.begin(), values.end());
                std::sort(result.begin(), result.end());
                values.clear();
                return result;
            }
        };

        using Values = std::vector<i32>;

        TEST_F(SystemTest, ProcessesMatchingEntitiesAtEveryLevel) {
            struct Level {
                Parallel parallel;
                u32      grain;
            };

            constexpr Level LEVELS[] = {
                {Parallel::Single, 1},
                {Parallel::Archetypes, 1},
                {Parallel::Chunks, 1},
                {Parallel::Chunks, 3'000},
                {Parallel::Entities, 7},
            };
            for (const Level& level : LEVELS) {
                for (const StringView name : {"move", "move_chunks"}) {
                    World&              world = make_world({{name, level.parallel, level.grain}});
                    std::vector<Entity> entities;
                    for (u32 i = 0; i < 5'000; ++i) {
                        entities.push_back(world.create());
                        world.add(entities[i], Position{static_cast<f32>(i), 0.0f});
                        if (i % 2) {
                            world.add(entities[i], Velocity{2.0f, 0.0f});
                        }

                        if (i % 3 == 0) {
                            world.add<Frozen>(entities[i]);
                        }

                        if (i % 5 == 0) {
                            world.add<Health>(entities[i]);
                        }
                    }

                    tick(world);
                    tick(world);
                    for (u32 i = 0; i < 5'000; ++i) {
                        const f32 expected = static_cast<f32>(i) + (i % 2 && i % 3 ? 2.0f : 0.0f);
                        ASSERT_EQ(world.find<Position>(entities[i])->x, expected);
                    }
                }
            }
        }

        TEST_F(SystemTest, PassesEntitiesAndOptionalComponents) {
            World&       world = make_world(make_list({"heal", "count_tick"}));
            const Entity bare  = world.create();
            const Entity full  = world.create();
            world.add<Health>(bare);
            world.add<Health>(full);
            world.add<Position>(full);
            world.add<Velocity>(full);
            tick(world, 3);
            EXPECT_EQ(world.find<Health>(bare)->value, 101);
            EXPECT_EQ(world.find<Health>(full)->value, 110);
            EXPECT_EQ(world.find<Velocity>(full)->y, 9.0f);
            EXPECT_EQ(world.get_data<Counter>().value, 3);
        }

        TEST_F(SystemTest, ReachesComponentsOfOtherEntities) {
            World&       world  = make_world(make_list({"follow", "push_targets"}));
            const Entity target = world.create();
            const Entity hunter = world.create();
            world.add(target, Position{4.0f, 0.0f});
            world.add(hunter, Target{.entity = target});
            world.add<Velocity>(hunter);
            tick(world);
            EXPECT_EQ(world.find<Velocity>(hunter)->x, 4.0f);
            EXPECT_EQ(world.find<Position>(target)->x, 5.0f);
            world.destroy(target);
            tick(world);
            EXPECT_EQ(world.find<Velocity>(hunter)->x, -1.0f);
        }

        TEST_F(SystemTest, FindsExactChangesOfTrackedComponents) {
            World&       world = make_world(make_list({"hurt_weak"}), make_list({"journal_changes"}));
            const Entity weak  = world.create();
            const Entity solid = world.create();
            world.add(weak, Health{5});
            world.add(solid, Health{50});
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), (Values{5, 50}));
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), Values{});

            // Several ticks before the reader runs lose nothing and report each entity once.
            tick(world);
            tick(world);
            tick(world);
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), Values{2});

            world.edit<Health>(solid)->value = 60;
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), Values{60});

            // A move to other chunks keeps unread changes and adds none for the rest.
            world.edit<Health>(solid)->value = 70;
            world.add<Position>(solid);
            world.add<Position>(weak);
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), Values{70});
        }

        TEST_F(SystemTest, PlainReferencesChangeEveryVisitedEntity) {
            World& world = make_world(make_list({"hurt_plain"}), make_list({"journal_changes"}));
            for (i32 i = 0; i < 3; ++i) {
                world.add(world.create(), Health{i});
            }

            run(world, ListKind::Frame, {});
            static_cast<void>(take_journal(world));
            tick(world);
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), (Values{-1, 0, 1}));
        }

        TEST_F(SystemTest, FindsChangesOfWholeChunksByDefault) {
            World&       world  = make_world({}, make_list({"journal_moves"}));
            const Entity first  = world.create();
            const Entity second = world.create();
            const Entity third  = world.create();
            world.add(first, Position{1.0f, 0.0f});
            world.add(second, Position{2.0f, 0.0f});
            world.add(third, Position{3.0f, 0.0f});
            world.add<Frozen>(third);
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), (Values{1, 2, 3}));
            world.edit<Position>(first)->x = 7.0f;
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), (Values{2, 7}));
        }

        void split(Context& context, Query<Read<Position>, Without<Frozen>> query) {
            query.each([&](Entity entity, const Position& position) {
                Commands&    commands = context.commands();
                const Entity copy     = commands.create();
                commands.add(copy, Position{position.x + 100.0f, 0.0f});
                commands.add<Frozen>(copy);
                commands.add<Mesh>(copy);
                commands.add<Frozen>(entity);
            });
        }

        void clean(Context& context, Query<Read<Position>, With<Mesh>> query) {
            query.each([&](Entity entity, const Position& position) {
                if (static_cast<i32>(position.x) % 2) {
                    context.commands().destroy(entity);
                } else {
                    context.commands().remove<Mesh>(entity);
                }
            });
        }

        void renew(Context& context, Query<With<Mesh>> query) {
            query.each([&](Entity entity) {
                context.commands().remove<Mesh>(entity);
                context.commands().add<Mesh>(entity);
            });
        }

        struct LostGroup {
            static constexpr StringView NAME = "test.lost_group";

            EntityGroup group;
        };

        void misuse_commands(Context& context, Query<Read<Target>, ReadWorld<LostGroup>> query) {
            Commands& commands = context.commands();
            query.each([&](const Target& target) {
                commands.add<Position>(target.entity);
                commands.remove<Position>(target.entity);
                commands.destroy(target.entity);
                commands.destroy(target.entity);
                commands.destroy(Entity{});
                const Entity lost = commands.create(query.read_data<LostGroup>().group);
                commands.add<Position>(lost);
                const Entity brief = commands.create();
                commands.add<Position>(brief);
                commands.destroy(brief);
                commands.add<Position>(brief);
            });
        }

        void read_removed(Context&, Query<Removed<Instance>, WriteWorld<Journal>> query) {
            query.each_removed<Instance>([&](Entity entity, const Instance& instance) {
                ASSERT_TRUE(entity);
                query.write_data<Journal>().values.push_back(static_cast<i32>(instance.id));
            });
        }

        void read_removed_again(Context& context, Query<Removed<Instance>, WriteWorld<Counter>> query) {
            static_cast<void>(context);
            query.each_removed<Instance>([&](Entity, const Instance&) { ++query.write_data<Counter>().value; });
        }

        class CommandTest : public SystemTest {
        protected:
            void SetUp() override {
                SystemTest::SetUp();
                m_registry->add("split"_sid, &split);
                m_registry->add("clean"_sid, &clean);
                m_registry->add("renew"_sid, &renew);
                m_registry->add_world_data<LostGroup>();
                m_registry->add("misuse_commands"_sid, &misuse_commands);
                m_registry->add("read_removed"_sid, &read_removed, {.parallel = Parallel::Single});
                m_registry->add("read_removed_again"_sid, &read_removed_again, {.parallel = Parallel::Single});
            }
        };

        TEST_F(CommandTest, AppliesCommandsAtSync) {
            World&       world  = make_world({{"split"}, {"move"}, {"sync"}, {"clean"}});
            const Entity entity = world.create();
            world.add(entity, Position{1.0f, 0.0f});
            const Entity other = world.create();
            world.add(other, Position{2.0f, 0.0f});
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 4u);
            EXPECT_TRUE(world.has<Frozen>(entity));

            // The commands after the only `sync` wait for the next one.
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 3u);
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 3u);
        }

        TEST_F(CommandTest, GivesTheSameResultForAnyBatchSize) {
            const auto simulate = [&](Parallel parallel, u32 grain) {
                World&              world = make_world({
                    {"split", parallel, grain},
                    {"sync"},
                    {"clean", parallel, grain},
                    {"sync"},
                });
                std::vector<Entity> entities;
                for (u32 i = 0; i < 3'000; ++i) {
                    entities.push_back(world.create());
                    world.add(entities.back(), Position{static_cast<f32>(i), 0.0f});
                }

                tick(world);
                std::vector<std::pair<u64, f32>> result;
                for (u32 i = 0; i < 6'000; ++i) {
                    for (u32 generation = 1; generation < 3; ++generation) {
                        if (const Position* position = world.find<Position>(Entity(i, generation))) {
                            result.emplace_back(Entity(i, generation).hash(), position->x);
                        }
                    }
                }

                return result;
            };

            const auto expected = simulate(Parallel::Single, 1);
            EXPECT_EQ(expected.size(), 4'500u);
            EXPECT_EQ(simulate(Parallel::Chunks, 1), expected);
            EXPECT_EQ(simulate(Parallel::Entities, 5), expected);
        }

        const Position     PREFAB_POSITIONS[]  = {{1.0f, 2.0f}, {3.0f, 4.0f}};
        const u32          PREFAB_REFERENCES[] = {offsetof(Target, entity)};
        const Target       PREFAB_TARGETS[]    = {{Entity::from_hash(2), 1}, {Entity::from_hash(1), 2}};
        const EntityColumn PREFAB_COLUMNS[]    = {
            {.component = "test.position"_sid, .values = std::as_bytes(Span<const Position>(PREFAB_POSITIONS))},
            {
                .component         = "test.target"_sid,
                .values            = std::as_bytes(Span<const Target>(PREFAB_TARGETS)),
                .entity_references = PREFAB_REFERENCES,
            },
        };
        const EntityBlock  PREFAB_BLOCKS[] = {{.entity_count = 2, .columns = PREFAB_COLUMNS}};
        const EntityPrefab PREFAB{.blocks = PREFAB_BLOCKS};

        void spawn(Context& context) {
            const Position positions[] = {{10.0f, 0.0f}, {20.0f, 0.0f}, {30.0f, 0.0f}};
            context.commands().instantiate(PREFAB, Span<const Position>(positions));
        }

        TEST_F(CommandTest, InstantiatesOnePrefabPerValue) {
            m_registry->add("spawn"_sid, &spawn);
            World& world = make_world(make_list({"spawn", "sync"}));
            tick(world);
            ASSERT_EQ(world.get_entity_count(), 6u);
            for (u32 i = 0; i < 3; ++i) {
                const Entity first(2 * i, 1);
                const Entity second(2 * i + 1, 1);
                EXPECT_EQ(world.find<Position>(first)->x, 10.0f * static_cast<f32>(i + 1));
                EXPECT_EQ(world.find<Position>(second)->x, 3.0f);
                EXPECT_EQ(world.find<Target>(first)->entity, second);
                EXPECT_EQ(world.find<Target>(second)->entity, first);
            }
        }

        /** @brief Create a copy in the group of each target and configure it. */
        void spawn_near(Context& context, Query<Read<Target>> query) {
            query.each([&](Entity spawner, const Target& target) {
                EXPECT_TRUE(context.contains(spawner));
                const wmoge::Optional<EntityGroup> group = context.find_group(target.entity);
                EXPECT_EQ(group.has_value(), context.contains(target.entity));
                if (group) {
                    const Entity copy = context.commands().instantiate(PREFAB, Position{5.0f, 0.0f}, *group);
                    EXPECT_TRUE(copy);
                    EXPECT_FALSE(context.contains(copy));
                    context.commands().add(copy, Health{7});
                    context.commands().remove<Target>(spawner);
                }
            });
        }

        TEST_F(CommandTest, InstantiatesOneConfiguredCopy) {
            m_registry->add("spawn_near"_sid, &spawn_near);
            World&            world  = make_world(make_list({"spawn_near", "sync"}));
            const EntityGroup group  = world.create_group();
            const Entity      target = world.create(group);
            world.add(world.create(), Target{.entity = target});
            world.add(world.create(), Target{.entity = Entity(500, 1)});
            tick(world);
            ASSERT_EQ(world.get_entity_count(), 5u);
            const Entity copy(3, 1);
            EXPECT_EQ(world.get_group(copy), group);
            EXPECT_EQ(world.find<Position>(copy)->x, 5.0f);
            EXPECT_EQ(world.find<Health>(copy)->value, 7);
            const Entity second = world.find<Target>(copy)->entity;
            EXPECT_EQ(world.get_group(second), group);
            EXPECT_EQ(world.find<Target>(second)->entity, copy);
        }

        TEST_F(CommandTest, AppliesLateCommandsBetweenRuns) {
            m_registry->add("spawn_near"_sid, &spawn_near);
            World&            world = make_world(make_list({"spawn_near"}));
            const EntityGroup group = world.create_group();
            world.add(world.create(), Target{.entity = world.create(group)});
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 2u);

            // The root is returned if its group is gone.
            world.destroy_group(group);
            world.sync();
            EXPECT_EQ(world.get_entity_count(), 1u);
            EXPECT_EQ(world.create().get_index(), 2u);
        }

        TEST_F(CommandTest, IgnoresCommandsForMissingEntitiesAndGroups) {
            World&            world  = make_world(make_list({"misuse_commands", "sync"}));
            const Entity      dead   = world.create();
            const Entity      sender = world.create();
            const EntityGroup group  = world.create_group();
            world.add(sender, Target{.entity = dead});
            world.destroy(dead);
            world.destroy_group(group);
            world.get_data<LostGroup>().group = group;
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 1u);
            EXPECT_EQ(world.get_components(sender).count(), 1u);
            EXPECT_FALSE(world.contains(dead));
        }

        TEST_F(CommandTest, EveryReaderSeesRemovedComponentsOnce) {
            World& world = make_world(make_list({"renew", "sync"}), make_list({"read_removed", "read_removed_again"}));
            const Entity entity = world.create();
            world.add<Mesh>(entity);
            world.edit<Instance>(entity)->id = 5;
            tick(world);
            EXPECT_EQ(world.find<Instance>(entity)->id, 0u);
            world.edit<Instance>(entity)->id = 6;
            tick(world);
            world.edit<Instance>(entity)->id = 7;
            world.destroy(entity);

            const EntityGroup group  = world.create_group();
            const Entity      member = world.create(group);
            world.add<Mesh>(member);
            world.edit<Instance>(member)->id = 8;
            world.destroy_group(group);

            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), (Values{5, 6, 7, 8}));
            EXPECT_EQ(world.get_data<Counter>().value, 4);
            run(world, ListKind::Frame, {});
            EXPECT_EQ(take_journal(world), Values{});
            EXPECT_EQ(world.get_data<Counter>().value, 4);
        }

        void shoot(Context&, Query<Read<Target>, Send<Damage>, Send<Unheard>> query) {
            query.each([&](Entity entity, const Target& target) {
                query.send(target.entity, Damage{static_cast<i32>(target.weight)});
                query.send(entity, Unheard{});
                query.send_to_world(Damage{1});
            });
        }

        void apply_damage(Context&, Query<Receive<Damage>, Write<Health>, Without<Frozen>> query) {
            query.each([](const Damage& damage, Mut<Health> health) { health.edit().value -= damage.amount; });
        }

        void count_damage(Context&, Query<Receive<Damage>, WriteWorld<Counter>> query) {
            query.each([&](Entity target, const Damage& damage) {
                query.write_data<Counter>().value += target ? damage.amount : 1'000;
            });
        }

        class MessageTest : public SystemTest {
        protected:
            void SetUp() override {
                SystemTest::SetUp();
                m_registry->add("shoot"_sid, &shoot);
                m_registry->add("apply_damage"_sid, &apply_damage);
                m_registry->add("count_damage"_sid, &count_damage, {.parallel = Parallel::Single});
            }
        };

        struct Selection {
            static constexpr StringView NAME = "test.selection";

            Span<const Entity> entities;
        };

        void change_selection(Context& context, Query<ReadWorld<Selection>, Send<Damage>> query) {
            // Long enough for several pages of commands.
            const Span<const Entity> entities = query.read_data<Selection>().entities;
            Commands&                commands = context.commands();
            commands.add(entities.first(3'000), Mesh{8});
            commands.add(entities, Position{4.0f, 5.0f});
            commands.remove<Mesh>(entities);
            commands.add<Frozen>(entities.first(entities.size() / 2));
            commands.destroy(entities.last(1'000));
            commands.add(entities.front(), Health{3});
            query.send(entities, Damage{2});
        }

        TEST_F(MessageTest, ChangesManyEntities) {
            m_registry->add_world_data<Selection>();
            m_registry->add("read_removed"_sid, &read_removed, {.parallel = Parallel::Single});
            m_registry->add("change_selection"_sid, &change_selection, {.parallel = Parallel::Single});
            World& world = make_world(make_list({"change_selection", "sync", "read_removed", "count_damage"}));
            std::vector<Entity> entities;
            for (u32 i = 0; i < 9'000; ++i) {
                entities.push_back(world.create());
            }

            entities.insert(entities.begin() + 5, Entity{});
            world.get_data<Selection>().entities = entities;
            tick(world);
            EXPECT_EQ(world.get_entity_count(), 8'000u);
            for (usize i = 0; i < entities.size() - 1'000; ++i) {
                if (entities[i]) {
                    ASSERT_EQ(world.find<Position>(entities[i])->y, 5.0f);
                    ASSERT_FALSE(world.has<Mesh>(entities[i]));
                    ASSERT_EQ(world.has<Frozen>(entities[i]), i < entities.size() / 2);
                }
            }

            EXPECT_EQ(world.find<Health>(entities[0])->value, 3);
            EXPECT_EQ(world.get_data<Counter>().value, 8'000 * 2);
            EXPECT_EQ(world.get_data<Journal>().values.size(), 2'999u);
        }

        TEST_F(MessageTest, DeliversEachMessageOnceToEveryReceiver) {
            // The first receiver runs before the sender, so it gets the messages one tick later.
            World&       world  = make_world(make_list({"apply_damage", "shoot", "count_damage"}));
            const Entity victim = world.create();
            world.add<Health>(victim);
            const Entity shooter = world.create();
            world.add(shooter, Target{.entity = victim, .weight = 3});
            tick(world);
            EXPECT_EQ(world.find<Health>(victim)->value, 100);
            EXPECT_EQ(world.get_data<Counter>().value, 1'003);
            world.remove<Target>(shooter);
            tick(world);
            EXPECT_EQ(world.find<Health>(victim)->value, 97);
            tick(world);
            EXPECT_EQ(world.find<Health>(victim)->value, 97);
            EXPECT_EQ(world.get_data<Counter>().value, 1'003);
        }

        TEST_F(MessageTest, IgnoresTargetsThatAreGoneOrDoNotMatch) {
            World&       world  = make_world(make_list({"apply_damage"}));
            const Entity gone   = world.create();
            const Entity bare   = world.create();
            const Entity frozen = world.create();
            const Entity victim = world.create();
            for (const Entity entity : {gone, frozen, victim}) {
                world.add<Health>(entity);
            }

            world.add<Frozen>(frozen);
            const Entity targets[] = {gone, bare, frozen, victim, Entity{}};
            world.send(targets, Damage{5});
            world.send_to_world(Damage{5});
            world.send(victim, Unheard{});
            world.destroy(gone);
            tick(world);
            EXPECT_EQ(world.find<Health>(frozen)->value, 100);
            EXPECT_EQ(world.find<Health>(victim)->value, 95);
            world.remove<Frozen>(frozen);
            tick(world);
            EXPECT_EQ(world.find<Health>(frozen)->value, 100);
        }

        TEST_F(MessageTest, GivesTheSameResultForAnyBatchSize) {
            struct Level {
                Parallel parallel;
                u32      grain;
            };

            constexpr u32 COUNT = 6'000;
            for (const Level& level : std::initializer_list<Level>{
                     {Parallel::Single, 1},
                     {Parallel::Archetypes, 1},
                     {Parallel::Chunks, 500},
                     {Parallel::Entities, 3},
                 }) {
                World&              world = make_world({
                    {"shoot", level.parallel, level.grain},
                    {"apply_damage", level.parallel, level.grain},
                    {"count_damage"},
                });
                std::vector<Entity> entities;
                for (u32 i = 0; i < COUNT; ++i) {
                    entities.push_back(world.create());
                    world.add(entities[i], Health{0});
                    if (i % 4 == 0) {
                        world.add<Position>(entities[i]);
                    }
                }

                for (u32 i = 0; i < COUNT; ++i) {
                    world.add(entities[i], Target{.entity = entities[i / 7], .weight = 2});
                }

                for (u32 i = 0; i < 3; ++i) {
                    tick(world);
                }

                for (u32 i = 0; i < COUNT; ++i) {
                    const i32 hits = i < COUNT / 7 ? 7 : i == COUNT / 7 ? static_cast<i32>(COUNT % 7) : 0;
                    ASSERT_EQ(world.find<Health>(entities[i])->value, -3 * 2 * hits) << i;
                }

                EXPECT_EQ(world.get_data<Counter>().value, static_cast<i32>(3 * COUNT * (2 + 1'000)));
            }
        }

        /** @brief Runs a list one system after another, with the batches of each on several threads. */
        void run_on_threads(World& world, PageAllocator& pages, const Step& step) {
            WorldRun world_run(world, ListKind::Tick, step);
            for (u32 node = 0; node < world.get_definition().size(ListKind::Tick); ++node) {
                if (world.get_definition().get_node(ListKind::Tick, node).is_sync) {
                    world_run.sync();
                    continue;
                }

                const u32                count = world_run.prepare(node);
                std::atomic<u32>         next{0};
                std::vector<std::thread> threads;
                for (u32 i = 0; i < 4; ++i) {
                    threads.emplace_back([&] {
                        ScratchAllocator scratch(pages);
                        for (u32 batch = next.fetch_add(1); batch < count; batch = next.fetch_add(1)) {
                            world_run.execute(node, batch, scratch);
                            scratch.reset();
                        }
                    });
                }

                for (std::thread& thread : threads) {
                    thread.join();
                }
            }
        }

        TEST_F(MessageTest, BatchesOnThreadsMatchTheSerialResult) {
            m_registry->add("split"_sid, &split);
            constexpr u32 COUNT    = 4'000;
            const auto    simulate = [&](bool is_threaded) {
                World&              world = make_world({
                    {"shoot", Parallel::Chunks, 200},
                    {"apply_damage", Parallel::Entities, 50},
                    {"split", Parallel::Entities, 50},
                    {"sync"},
                    {"count_damage"},
                });
                std::vector<Entity> entities;
                for (u32 i = 0; i < COUNT; ++i) {
                    entities.push_back(world.create());
                    world.add(entities[i], Health{0});
                    world.add(entities[i], Position{static_cast<f32>(i), 0.0f});
                    world.add(entities[i], Target{.entity = entities[i / 3], .weight = i});
                }

                for (u32 i = 0; i < 3; ++i) {
                    if (is_threaded) {
                        run_on_threads(world, *m_pages, {});
                    } else {
                        tick(world);
                    }
                }

                std::vector<i32> result{world.get_data<Counter>().value, static_cast<i32>(world.get_entity_count())};
                for (const Entity entity : entities) {
                    result.push_back(world.find<Health>(entity)->value);
                }

                // Numbers of new entities depend on the threads, but their values do not.
                std::vector<i32> copies;
                for (u32 i = COUNT; i < 2 * COUNT; ++i) {
                    copies.push_back(static_cast<i32>(world.find<Position>(Entity(i, 1))->x));
                }

                std::sort(copies.begin(), copies.end());
                result.insert(result.end(), copies.begin(), copies.end());
                return result;
            };

            EXPECT_EQ(simulate(true), simulate(false));
        }

        void use_scratch(Context& context, Query<Read<Position>, WriteWorld<Counter>> query) {
            // More than one page, so the memory cannot come from a page that is free by accident.
            i32* values[4] = {};
            for (i32*& value : values) {
                value  = static_cast<i32*>(context.scratch().allocate(16'000));
                *value = 0;
            }

            query.each([&](Entity entity, const Position&) { ++*values[entity.get_index() % 4]; });
            for (const i32* value : values) {
                query.write_data<Counter>().value += *value;
            }
        }

        TEST_F(MessageTest, ProvidesScratchMemory) {
            m_registry->add("use_scratch"_sid, &use_scratch, {.parallel = Parallel::Single});
            World& world = make_world(make_list({"use_scratch"}));
            tick(world);
            for (u32 i = 0; i < 100; ++i) {
                world.add<Position>(world.create());
            }

            tick(world);
            EXPECT_EQ(world.get_data<Counter>().value, 100);
        }

        TEST_F(MessageTest, WorldsDoNotAffectEachOther) {
            define(make_list({"shoot", "apply_damage"}));
            World        first(*m_definition, {.allocator = *m_pages});
            World        second(*m_definition, {.allocator = *m_pages});
            const Entity a = first.create();
            const Entity b = second.create();
            EXPECT_EQ(a, b);
            first.add<Health>(a);
            second.add<Health>(b);
            first.add(a, Target{.entity = a, .weight = 4});
            tick(first);
            tick(second);
            tick(second);
            EXPECT_EQ(first.find<Health>(a)->value, 96);
            EXPECT_EQ(second.find<Health>(b)->value, 100);
        }

        TEST_F(MessageTest, SteadyFramesAllocateNothing) {
            World& world = make_world(make_list({"apply_damage", "shoot", "count_damage", "heal", "move", "sync"}));
            std::vector<Entity> entities;
            for (u32 i = 0; i < 4'000; ++i) {
                entities.push_back(world.create());
                world.add<Health>(entities[i]);
                world.add<Position>(entities[i]);
                world.add<Velocity>(entities[i]);
                world.add(entities[i], Target{.entity = entities[i / 2]});
            }

            for (u32 i = 0; i < 4; ++i) {
                tick(world);
            }

            const u64   sequence = memory::get_allocation_sequence();
            const usize pages    = m_pages->capacity();
            for (u32 i = 0; i < 20; ++i) {
                tick(world);
            }

            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
            EXPECT_EQ(m_pages->capacity(), pages);
        }

    } // namespace
} // namespace wmoge::ecs
