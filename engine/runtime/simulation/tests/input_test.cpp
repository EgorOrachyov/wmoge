// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/input/input_settings.generated.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/simulation/input.hpp>

#include <gtest/gtest.h>

namespace wmoge::simulation {

    namespace {

        /** @brief One button and one direction on the keyboard. */
        class TestLoader final : public input::InputLoader {
        public:
            [[nodiscard]] Result<input::InputFiles> load(io::FileSystem&, Allocator&) override {
                constexpr auto DEVICE = input::DeviceKind::KeyboardMouse;
                m_bindings[0] = {.action = 0, .slot = {.binding = input::parse_binding("Space", DEVICE).value()}};
                m_bindings[1] = {
                    .action = 1,
                    .slot   = {.binding = input::parse_binding("W", DEVICE).value(), .direction = input::Direction::Up},
                };
                m_layout = {.name = "keyboard", .device = DEVICE, .bindings = m_bindings};
                return input::InputFiles{.sets = {&m_set, 1}, .layouts = {&m_layout, 1}, .has_errors = false};
            }

            void release() override {}

        private:
            input::ActionDesc        m_actions[2] = {{"jump"}, {"move", input::ActionKind::Axis2D}};
            input::ActionSetDesc     m_set        = {.name = "gameplay", .actions = m_actions};
            input::LayoutBindingDesc m_bindings[2];
            input::LayoutDesc        m_layout;
        };

        struct Jumps {
            static constexpr StringView NAME = "test.Jumps";

            u32  count = 0;
            Vec2 move;
        };

        void count_jumps(ecs::Context&, ecs::Query<ecs::ReadWorld<WorldInput>, ecs::WriteWorld<Jumps>> query) {
            const auto& input = query.read_data<WorldInput>();
            auto&       jumps = query.write_data<Jumps>();
            jumps.count += input.is_pressed("gameplay.jump"_sid) ? 1 : 0;
            jumps.move = input.get_value("gameplay.move"_sid);
        }

        TEST(WorldInputTest, OnlyTheSelectedWorldReceivesInput) {
            SystemAllocator      allocator;
            io::FileSystem       files;
            io::AsyncIo          async_io(files);
            const schema::Type*  storage[32] = {};
            schema::TypeRegistry types(storage);
            ASSERT_TRUE(schema::register_input(types));
            types.freeze();
            config::Settings settings(allocator);
            ASSERT_TRUE(settings.initialize(types));
            ASSERT_TRUE(files.initialize({}));
            ASSERT_TRUE(async_io.initialize({.thread_count = 2, .max_requests = 8}));
            TestLoader         loader;
            input::InputSystem input(allocator, files, async_io, settings);
            ASSERT_TRUE(input.initialize({.loader = &loader}));
            input.push_set("gameplay"_sid);

            PageAllocator pages;
            ASSERT_TRUE(pages.initialize({
                .page_size      = ecs::WORLD_PAGE_SIZE,
                .page_alignment = ecs::MAX_ALIGNMENT,
                .max_pages      = 64,
            }));
            ecs::Registry systems(allocator);
            systems.add_world_data<WorldInput>();
            systems.add_world_data<Jumps>();
            systems.add("count_jumps"_sid, &count_jumps, {.parallel = ecs::Parallel::Single});
            constexpr ecs::SystemEntry LOGIC[]    = {{.name = "count_jumps"}};
            const auto                 definition = ecs::create_definition(systems, {.name = "test", .logic = LOGIC});
            ASSERT_TRUE(definition);
            ecs::World game(definition.value(), {.allocator = pages, .max_entities = 64});
            ecs::World preview(definition.value(), {.allocator = pages, .max_entities = 64});

            platform::TimePoint now{std::chrono::seconds(100)};
            const auto          send = [&](platform::Key key, bool is_pressed) {
                platform::Event event;
                event.type = is_pressed ? platform::EventType::KeyPressed : platform::EventType::KeyReleased;
                event.time = now;
                event.key  = {.key = key, .modifiers = {}};
                input.process(event);
            };
            const auto run_frame = [&](ecs::World& selected, bool is_paused = false) {
                now += std::chrono::milliseconds(10);
                input.update(std::chrono::milliseconds(10), now);
                set_input(selected, input);
                for (ecs::World* const world : {&game, &preview}) {
                    if (!is_paused) {
                        ecs::run(*world, ecs::ListKind::Logic, {.delta_time = 0.01f});
                    }
                }
            };

            // A press counts once, and only in the selected world.
            send(platform::Key::Space, true);
            send(platform::Key::W, true);
            run_frame(game);
            run_frame(game);
            EXPECT_EQ(game.get_data<Jumps>().count, 1u);
            EXPECT_EQ(game.get_data<Jumps>().move, Vec2(0.0f, 1.0f));
            EXPECT_EQ(preview.get_data<Jumps>().count, 0u);
            EXPECT_EQ(preview.get_data<Jumps>().move, Vec2());

            // Nobody jumps later because of a press during a pause.
            send(platform::Key::Space, false);
            run_frame(game);
            send(platform::Key::Space, true);
            run_frame(game, true);
            run_frame(game);
            EXPECT_EQ(game.get_data<Jumps>().count, 1u);
            EXPECT_TRUE(game.get_data<WorldInput>().is_active("gameplay.jump"_sid));

            // The world that loses the input stops moving.
            clear_input(game);
            run_frame(preview);
            EXPECT_EQ(game.get_data<Jumps>().move, Vec2());
            EXPECT_EQ(preview.get_data<Jumps>().move, Vec2(0.0f, 1.0f));
            input.shutdown();
            async_io.shutdown();
            files.shutdown();
        }

    } // namespace

} // namespace wmoge::simulation
