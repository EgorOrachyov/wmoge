// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "ecs_test_utils.hpp"

#include <algorithm>

namespace wmoge::ecs {
    namespace {

        using namespace test;

        struct Stranger {
            static constexpr StringView NAME = "test.stranger";

            u32 value = 0;
        };

        void read_position(Context&, Query<Read<Position>>) {}
        void read_position_too(Context&, Query<Optional<Read<Position>>>) {}
        void write_position(Context&, Query<Write<Position>>) {}
        void write_velocity(Context&, Query<Write<Velocity>, With<Position>>) {}
        void send_damage(Context&, Query<Send<Damage>>) {}
        void send_damage_too(Context&, Query<Send<Damage>>) {}
        void receive_damage(Context&, Query<Receive<Damage>, Read<Health>>) {}
        void receive_damage_too(Context&, Query<Receive<Damage>, With<Health>>) {}
        void read_counter(Context&, Query<ReadWorld<Counter>>) {}
        void write_counter(Context&, Query<WriteWorld<Counter>>) {}
        void write_any(Context&, Query<Read<Target>, WriteAny<Position>>) {}
        void write_world(Context&, Query<Read<Target>, WriteWorld<Counter>>) {}
        void read_own_type(Context&, Query<Write<Position>, ReadAny<Position>>) {}
        void read_removal(Context&, Query<Read<Position>, Removed<Instance>>) {}
        void read_untracked_removal(Context&, Query<Removed<Position>>) {}
        void receive_alone(Context&, Query<Receive<Damage>>) {}
        void use_stranger(Context&, Query<Read<Stranger>>) {}
        void contradict(Context&, Query<Read<Position>, Without<Position>>) {}

        class DefinitionTest : public EcsTest {
        protected:
            void SetUp() override {
                EcsTest::SetUp();
                m_registry->add("read_position"_sid, &read_position);
                m_registry->add("read_position_too"_sid, &read_position_too);
                m_registry->add("write_position"_sid, &write_position);
                m_registry->add("write_velocity"_sid, &write_velocity);
                m_registry->add("send_damage"_sid, &send_damage);
                m_registry->add("send_damage_too"_sid, &send_damage_too);
                m_registry->add("receive_damage"_sid, &receive_damage);
                m_registry->add("receive_damage_too"_sid, &receive_damage_too);
                m_registry->add("read_counter"_sid, &read_counter);
                m_registry->add("write_counter"_sid, &write_counter);
                m_registry->add("write_any"_sid, &write_any);
                m_registry->add("write_world"_sid, &write_world);
                m_registry->add("read_own_type"_sid, &read_own_type);
                m_registry->add("read_removal"_sid, &read_removal);
                m_registry->add("read_untracked_removal"_sid, &read_untracked_removal);
                m_registry->add("receive_alone"_sid, &receive_alone);
                m_registry->add("use_stranger"_sid, &use_stranger);
                m_registry->add("contradict"_sid, &contradict);
            }

            [[nodiscard]] bool conflicts(StringView first, StringView second) {
                define(make_list({first, second}));
                const bool result = m_definition->has_conflict(ListKind::Tick, 0, 1);
                EXPECT_EQ(result, m_definition->has_conflict(ListKind::Tick, 1, 0));
                EXPECT_EQ(result, m_definition->get_node(ListKind::Tick, 1).dependencies.size() == 1);
                return result;
            }

            [[nodiscard]] bool is_rejected(const std::vector<SystemEntry>& tick, StringView text) {
                m_sink.text.clear();
                const Result<WorldDefinition> definition =
                    create_definition(*m_registry, {.name = "game", .tick = tick});
                return definition.status() == StatusCode::InvalidArgument && has_log(text) && has_log("World 'game'");
            }

            [[nodiscard]] std::vector<u32> get_dependencies(u32 node) const {
                const Span<const u32> indices = m_definition->get_node(ListKind::Tick, node).dependencies;
                std::vector<u32>      result(indices.begin(), indices.end());
                std::sort(result.begin(), result.end());
                return result;
            }
        };

        TEST_F(DefinitionTest, FindsConflicts) {
            EXPECT_FALSE(conflicts("read_position", "read_position_too"));
            EXPECT_TRUE(conflicts("read_position", "write_position"));
            EXPECT_TRUE(conflicts("write_position", "read_position_too"));
            EXPECT_FALSE(conflicts("write_position", "write_velocity"));
            EXPECT_FALSE(conflicts("send_damage", "send_damage_too"));
            EXPECT_FALSE(conflicts("receive_damage", "receive_damage_too"));
            EXPECT_TRUE(conflicts("send_damage", "receive_damage"));
            EXPECT_TRUE(conflicts("receive_damage", "send_damage"));
            EXPECT_TRUE(conflicts("read_counter", "write_counter"));
            EXPECT_TRUE(conflicts("read_position", "sync"));
            EXPECT_TRUE(conflicts("sync", "sync"));
        }

        TEST_F(DefinitionTest, KeepsOnlyDirectDependencies) {
            define(make_list({
                "write_position",
                "write_velocity",
                "read_position",
                "read_position_too",
                "sync",
                "read_counter",
                "write_counter",
                "sync",
            }));
            using Indices = std::vector<u32>;
            EXPECT_EQ(get_dependencies(0), Indices{});
            EXPECT_EQ(get_dependencies(1), Indices{});
            EXPECT_EQ(get_dependencies(2), Indices{0});
            EXPECT_EQ(get_dependencies(3), Indices{0});
            EXPECT_EQ(get_dependencies(4), (Indices{1, 2, 3}));
            EXPECT_EQ(get_dependencies(5), Indices{4});
            EXPECT_EQ(get_dependencies(6), Indices{5});
            EXPECT_EQ(get_dependencies(7), Indices{6});
        }

        TEST_F(DefinitionTest, DescribesSystems) {
            define({{"read_position", Parallel::Entities, 5}, {"write_counter"}, {"sync"}}, {{"receive_damage"}});
            const SystemNode first = m_definition->get_node(ListKind::Tick, 0);
            EXPECT_EQ(first.name, "read_position"_sid);
            EXPECT_EQ(first.parallel, Parallel::Entities);
            EXPECT_EQ(first.grain, 5u);
            EXPECT_EQ(m_definition->get_node(ListKind::Tick, 1).parallel, Parallel::Single);
            EXPECT_TRUE(m_definition->get_node(ListKind::Tick, 2).is_sync);
            EXPECT_EQ(m_definition->size(ListKind::Frame), 1u);
            EXPECT_TRUE(m_definition->get_node(ListKind::Frame, 0).has_messages);
        }

        TEST_F(DefinitionTest, ReportsInvalidLists) {
            EXPECT_TRUE(is_rejected({{"nothing"}}, "'nothing' is not registered"));
            EXPECT_TRUE(is_rejected({{"read_counter"}, {"read_counter"}}, "'read_counter' is listed twice"));
            EXPECT_TRUE(is_rejected({{"read_position", {}, 0}}, "'read_position' needs a valid"));
            EXPECT_TRUE(is_rejected({{"sync", Parallel::Single}}, "'sync' cannot have"));
            EXPECT_TRUE(is_rejected({{"use_stranger"}}, "'use_stranger' uses 'test.stranger'"));
            EXPECT_TRUE(is_rejected({{"contradict"}}, "'contradict' requires and excludes"));
            EXPECT_TRUE(is_rejected({{"read_untracked_removal"}}, "'read_untracked_removal' reads removed"));

            // All problems are reported together.
            EXPECT_TRUE(is_rejected({{"nothing"}, {"use_stranger"}}, "'nothing'"));
            EXPECT_TRUE(has_log("'use_stranger'"));
        }

        TEST_F(DefinitionTest, RequiresTheLevelSingleForSharedWrites) {
            for (const StringView name :
                 {"write_any", "write_world", "read_own_type", "read_removal", "receive_alone"}) {
                EXPECT_TRUE(is_rejected({{name}}, name)) << name;
                define({{name, Parallel::Single}});
            }
        }

        TEST_F(DefinitionTest, ReportsInvalidRegistrations) {
            m_registry->add_component<Position>();
            EXPECT_TRUE(is_rejected({}, "the registry has errors"));
        }

    } // namespace
} // namespace wmoge::ecs
