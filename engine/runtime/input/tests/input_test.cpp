// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/input/input_system.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/schema/schema_services.hpp>

#include "io_test_utils.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::input {

    namespace {

        using platform::Event;
        using platform::EventType;
        using platform::GamepadAxis;
        using platform::GamepadButton;
        using platform::Key;
        using platform::MouseButton;
        using std::chrono::milliseconds;

        constexpr StringView PATH = "user:/input.cfg";

        /** @brief Actions and layouts written in C++. */
        class TestLoader final : public InputLoader {
        public:
            struct Item {
                StringView name;
                StringView keys;
                Trigger    trigger   = Trigger::Press;
                Direction  direction = Direction::None;
                bool       invert    = false;
                f32        scale     = 1.0f;
            };

            struct TestLayout {
                StringView        name;
                DeviceKind        device;
                std::vector<Item> items;
            };

            [[nodiscard]] Result<InputFiles> load(io::FileSystem&, Allocator&) override {
                m_bindings.reserve(layouts.size());
                for (const TestLayout& layout : layouts) {
                    std::vector<LayoutBindingDesc>& bindings = m_bindings.emplace_back();
                    for (const Item& item : layout.items) {
                        const auto binding = parse_binding(item.keys, layout.device);
                        EXPECT_TRUE(binding) << item.keys;
                        bindings.push_back({
                            .action = find(item.name),
                            .slot   = {
                                .binding   = binding.value_or(Binding()),
                                .trigger   = item.trigger,
                                .direction = item.direction,
                                .invert    = item.invert,
                                .scale     = item.scale
                            },
                        });
                    }

                    m_layouts.push_back({.name = layout.name, .device = layout.device, .bindings = bindings});
                }

                return InputFiles{.sets = m_sets, .layouts = m_layouts, .has_errors = false};
            }

            void release() override {
                m_bindings.clear();
                m_layouts.clear();
            }

            std::vector<TestLayout> layouts = {
                {"keyboard_default",
                 DeviceKind::KeyboardMouse,
                 {
                     {"gameplay.move", "W", Trigger::Press, Direction::Up},
                     {"gameplay.move", "S", Trigger::Press, Direction::Down},
                     {"gameplay.move", "A", Trigger::Press, Direction::Left},
                     {"gameplay.move", "D", Trigger::Press, Direction::Right},
                     {"gameplay.look", "MouseMotion"},
                     {"gameplay.zoom", "MouseWheel"},
                     {"gameplay.interact", "E"},
                     {"gameplay.interact", "Enter"},
                     {"gameplay.aim", "MouseRight"},
                     {"gameplay.sprint", "LeftShift"},
                     {"gameplay.reload", "R", Trigger::Tap},
                     {"gameplay.check_ammo", "Shift+R"},
                     {"gameplay.inspect", "R", Trigger::Hold},
                     {"gameplay.scale_item", "Ctrl+MouseWheel"},
                     {"gameplay.crouch", "C", Trigger::Tap},
                     {"gameplay.roll", "C", Trigger::DoubleTap},
                     {"gameplay.dodge", "A", Trigger::DoubleTap},
                     {"gameplay.dodge", "D", Trigger::DoubleTap},
                     {"gameplay.flashlight", "Ctrl", Trigger::Tap},
                     {"gameplay.lean", "Q", Trigger::Press, Direction::Down},
                     {"gameplay.lean", "Z", Trigger::Press, Direction::Up},
                     {"menu.accept", "E"},
                     {"menu.scroll", "MouseWheel"},
                     {"debug.fly", "F"},
                     {"debug.camera", "E"},
                 }},
                {"gamepad_default",
                 DeviceKind::Gamepad,
                 {
                     {"gameplay.move", "LeftStick"},
                     {"gameplay.look", "RightStick"},
                     {"gameplay.interact", "X"},
                     {"gameplay.aim", "LeftTrigger"},
                     {"gameplay.heal", "LeftShoulder+X"},
                     {"gameplay.rotate_item", "LeftShoulder+LeftStick"},
                     {"gameplay.lean", "RightTrigger"},
                     {"menu.accept", "A"},
                 }},
                {"gamepad_left_handed",
                 DeviceKind::Gamepad,
                 {{"gameplay.move", "RightStick"}, {"gameplay.look", "LeftStick", Trigger::Press, {}, true, 2.0f}}},
            };

        private:
            [[nodiscard]] u32 find(StringView name) const {
                u32 index = 0;
                for (const ActionSetDesc& set : m_sets) {
                    for (const ActionDesc& action : set.actions) {
                        if (std::string(set.name) + "." + std::string(action.name) == name) {
                            return index;
                        }

                        ++index;
                    }
                }

                ADD_FAILURE() << name;
                return index;
            }

        private:
            std::vector<ActionDesc> m_gameplay = {
                {"move", ActionKind::Axis2D},
                {"look", ActionKind::Look},
                {"zoom", ActionKind::Axis},
                {"interact"},
                {"aim"},
                {"sprint"},
                {"reload"},
                {"check_ammo"},
                {"inspect"},
                {"scale_item", ActionKind::Axis},
                {"crouch"},
                {"roll"},
                {"dodge"},
                {"flashlight"},
                {"lean", ActionKind::Axis},
                {"heal"},
                {"rotate_item", ActionKind::Axis2D},
            };
            std::vector<ActionDesc> m_menu = {
                {"accept", ActionKind::Button, ButtonMode::Hold, true},
                {"scroll", ActionKind::Axis},
            };
            std::vector<ActionDesc>    m_debug = {{"fly"}, {"camera"}};
            std::vector<ActionSetDesc> m_sets  = {
                {.name = "gameplay", .cursor = platform::CursorMode::Captured, .actions = m_gameplay},
                {.name = "menu", .cursor = platform::CursorMode::Normal, .actions = m_menu},
                {.name = "debug", .is_pass_through = true, .actions = m_debug},
            };
            std::vector<std::vector<LayoutBindingDesc>> m_bindings;
            std::vector<LayoutDesc>                     m_layouts;
        };

        class InputTest : public io::test::IoTest {
        protected:
            void SetUp() override {
                IoTest::SetUp();
                static_cast<void>(m_files.remove_file(PATH));
                ASSERT_TRUE(schema::register_input(m_types));
                m_types.freeze();
                m_settings = std::make_unique<config::Settings>(m_allocator);
                ASSERT_TRUE(m_settings->initialize(m_types));
                m_io = std::make_unique<io::AsyncIo>(m_files);
                ASSERT_TRUE(m_io->initialize({.thread_count = 2, .max_requests = 8}));
                start();
            }

            void TearDown() override {
                m_input.reset();
                m_io->shutdown();
                m_io.reset();
                m_settings.reset();
                static_cast<void>(m_files.remove_file(PATH));
                IoTest::TearDown();
            }

            void start() {
                m_input.reset();
                m_input = std::make_unique<InputSystem>(m_allocator, m_files, *m_io, *m_settings);
                ASSERT_TRUE(m_input->initialize({.loader = &m_loader, .player_file = PATH}));
                m_input->push_set("gameplay"_sid);
            }

            void send(Event event, bool is_consumed = false) {
                event.time = m_now;
                m_input->process(event, is_consumed);
            }

            void key(Key code, bool is_pressed, bool is_consumed = false) {
                Event event;
                event.type = is_pressed ? EventType::KeyPressed : EventType::KeyReleased;
                event.key  = {.key = code, .modifiers = {}};
                send(event, is_consumed);
            }

            void tap(Key code) {
                key(code, true);
                key(code, false);
            }

            void mouse(f32 x, f32 y) {
                Event event;
                event.type   = EventType::MouseRawMoved;
                event.motion = {.delta_x = x, .delta_y = y};
                send(event);
            }

            void wheel(f32 y) {
                Event event;
                event.type  = EventType::MouseWheel;
                event.wheel = {.y = y};
                send(event);
            }

            void button(GamepadButton code, bool is_pressed, u32 gamepad = 0) {
                Event event;
                event.type           = EventType::GamepadButtonChanged;
                event.gamepad_button = {.gamepad = gamepad, .button = code, .is_pressed = is_pressed};
                send(event);
            }

            void axis(GamepadAxis code, f32 value, u32 gamepad = 0, bool is_consumed = false) {
                Event event;
                event.type         = EventType::GamepadAxisChanged;
                event.gamepad_axis = {.gamepad = gamepad, .axis = code, .value = value};
                send(event, is_consumed);
            }

            void plain(EventType type, u32 gamepad = 0) {
                Event event;
                event.type    = type;
                event.gamepad = gamepad;
                send(event);
            }

            void update(milliseconds time = milliseconds(10)) {
                m_now += time;
                m_input->update(time, m_now);
            }

            [[nodiscard]] bool pressed(StringId action) const { return m_input->is_pressed(action); }
            [[nodiscard]] bool active(StringId action) const { return m_input->is_active(action); }

            const schema::Type*               m_type_storage[32] = {};
            schema::TypeRegistry              m_types{m_type_storage};
            std::unique_ptr<config::Settings> m_settings;
            std::unique_ptr<io::AsyncIo>      m_io;
            TestLoader                        m_loader;
            std::unique_ptr<InputSystem>      m_input;
            platform::TimePoint               m_now{std::chrono::seconds(100)};
        };

        TEST_F(InputTest, ReadsNamesOfControls) {
            for (const DeviceKind device : {DeviceKind::KeyboardMouse, DeviceKind::Gamepad}) {
                u32 count = 0;
                for (u32 number = 0; number <= 0xffff; ++number) {
                    const Control    control = unpack(static_cast<u16>(number));
                    const StringView name    = get_control_name(control);
                    if (!name.empty() && control.get_device() == device) {
                        ++count;
                        const auto found = find_control(name, device);
                        ASSERT_TRUE(found) << name;
                        EXPECT_EQ(*found, control) << name;
                        EXPECT_EQ(pack(*found), number);
                    }
                }

                EXPECT_GE(count, 19u);
            }

            const auto binding = parse_binding("Shift + Ctrl+R", DeviceKind::KeyboardMouse);
            ASSERT_TRUE(binding);
            EXPECT_EQ(to_text(*binding), "Shift+Ctrl+R");
            EXPECT_TRUE(binding->overlaps(*parse_binding("LeftControl+LeftShift+R", DeviceKind::KeyboardMouse)));
            EXPECT_FALSE(binding->overlaps(*parse_binding("Shift+R", DeviceKind::KeyboardMouse)));
            for (const StringView text : {"", "+", "R+", "Unknown", "Count", "A+B+C+D", "MouseWheel+R", "LeftStick"}) {
                EXPECT_FALSE(parse_binding(text, DeviceKind::KeyboardMouse)) << text;
            }
        }

        TEST_F(InputTest, CountsShortPressesOnce) {
            tap(Key::E);
            update();
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            EXPECT_TRUE(active("gameplay.interact"_sid));
            update();
            EXPECT_FALSE(pressed("gameplay.interact"_sid));
            EXPECT_TRUE(m_input->is_released("gameplay.interact"_sid));
            update();
            EXPECT_FALSE(m_input->is_released("gameplay.interact"_sid));

            key(Key::E, true);
            update();
            key(Key::Enter, true);
            update();
            EXPECT_TRUE(active("gameplay.interact"_sid));
            key(Key::E, false);
            update(milliseconds(50));
            EXPECT_TRUE(active("gameplay.interact"_sid));
            EXPECT_GT(m_input->get_held_time("gameplay.interact"_sid), 0.04f);
            key(Key::Enter, false);
            update();
            EXPECT_TRUE(m_input->is_released("gameplay.interact"_sid));

            tap(Key::W);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2(0.0f, 1.0f));
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
        }

        TEST_F(InputTest, CalculatesAxes) {
            key(Key::W, true);
            key(Key::D, true);
            key(Key::Z, true);
            mouse(100.0f, 50.0f);
            wheel(1.0f);
            wheel(2.0f);
            update();
            const Vec2 move = m_input->get_axis2d("gameplay.move"_sid);
            EXPECT_NEAR(std::hypot(move.x, move.y), 1.0f, 1e-6f);
            EXPECT_GT(move.x, 0.0f);
            EXPECT_GT(move.y, 0.0f);
            EXPECT_EQ(m_input->get_axis("gameplay.lean"_sid), 1.0f);
            EXPECT_EQ(m_input->get_axis("gameplay.zoom"_sid), 3.0f);
            const Vec2 look = m_input->get_look("gameplay.look"_sid);
            EXPECT_NEAR(look.x, 0.17453f, 1e-4f);
            EXPECT_NEAR(look.y, -0.08727f, 1e-4f);
            update();
            EXPECT_EQ(m_input->get_look("gameplay.look"_sid), Vec2());

            key(Key::W, false);
            key(Key::D, false);
            axis(GamepadAxis::LeftX, 0.1f);
            axis(GamepadAxis::RightX, 1.0f);
            axis(GamepadAxis::RightTrigger, 0.25f);
            key(Key::Z, false);
            update(milliseconds(500));
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
            EXPECT_NEAR(m_input->get_look("gameplay.look"_sid).x, 1.5708f, 1e-4f);
            EXPECT_EQ(m_input->get_axis("gameplay.lean"_sid), 0.25f);
            axis(GamepadAxis::LeftY, -0.575f);
            axis(GamepadAxis::LeftX, 0.0f);
            update();
            EXPECT_NEAR(m_input->get_axis2d("gameplay.move"_sid).y, 0.5f, 1e-5f);

            InputSettings settings;
            settings.gamepad_layout.assign("gamepad_left_handed");
            settings.stick_sensitivity = 0.5f;
            settings.invert_look       = true;
            m_input->apply_settings(settings);
            axis(GamepadAxis::LeftY, -1.0f);
            update(milliseconds(500));
            EXPECT_NEAR(m_input->get_look("gameplay.look"_sid).y, 1.5708f, 1e-4f);
        }

        TEST_F(InputTest, PrefersLongerCombinations) {
            key(Key::LeftShift, true);
            update();
            EXPECT_TRUE(active("gameplay.sprint"_sid));
            key(Key::E, true);
            key(Key::R, true);
            update();
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            EXPECT_TRUE(pressed("gameplay.check_ammo"_sid));
            EXPECT_TRUE(active("gameplay.sprint"_sid));
            EXPECT_FALSE(active("gameplay.reload"_sid));

            // Releasing the held key first ends the action and starts no other.
            key(Key::LeftShift, false);
            update(milliseconds(600));
            EXPECT_TRUE(m_input->is_released("gameplay.check_ammo"_sid));
            EXPECT_FALSE(active("gameplay.inspect"_sid));
            key(Key::R, false);
            update();
            EXPECT_FALSE(active("gameplay.reload"_sid));
            tap(Key::R);
            update();
            EXPECT_TRUE(pressed("gameplay.reload"_sid));

            // A key pressed before the held one keeps its action.
            key(Key::R, true);
            key(Key::RightShift, true);
            update();
            EXPECT_FALSE(active("gameplay.check_ammo"_sid));
        }

        TEST_F(InputTest, CombinesWheelAndSticks) {
            key(Key::LeftControl, true);
            wheel(1.0f);
            key(Key::LeftControl, false);
            wheel(2.0f);
            update();
            EXPECT_EQ(m_input->get_axis("gameplay.scale_item"_sid), 1.0f);
            EXPECT_EQ(m_input->get_axis("gameplay.zoom"_sid), 2.0f);
            EXPECT_FALSE(active("gameplay.flashlight"_sid)); // The key was used in a combination.
            tap(Key::RightControl);
            update();
            EXPECT_TRUE(pressed("gameplay.flashlight"_sid));

            axis(GamepadAxis::LeftX, 1.0f);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).x, 1.0f);
            button(GamepadButton::LeftShoulder, true);
            button(GamepadButton::X, true);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
            EXPECT_EQ(m_input->get_axis2d("gameplay.rotate_item"_sid).x, 1.0f);
            EXPECT_TRUE(pressed("gameplay.heal"_sid));
            EXPECT_FALSE(active("gameplay.interact"_sid));
            button(GamepadButton::LeftShoulder, false);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).x, 1.0f);
            EXPECT_FALSE(active("gameplay.interact"_sid));
        }

        TEST_F(InputTest, FiresTriggers) {
            // Tap and Hold share a key.
            key(Key::R, true);
            update(milliseconds(200));
            EXPECT_NEAR(m_input->get_hold_progress("gameplay.inspect"_sid), 0.5f, 1e-4f);
            EXPECT_FALSE(active("gameplay.reload"_sid));
            update(milliseconds(250));
            EXPECT_TRUE(pressed("gameplay.inspect"_sid));
            update();
            EXPECT_TRUE(active("gameplay.inspect"_sid));
            EXPECT_EQ(m_input->get_hold_progress("gameplay.inspect"_sid), 1.0f);
            key(Key::R, false);
            update();
            EXPECT_FALSE(active("gameplay.inspect"_sid));
            EXPECT_FALSE(active("gameplay.reload"_sid));

            // A long frame does not lose the hold.
            key(Key::R, true);
            m_now += milliseconds(450);
            key(Key::R, false);
            update();
            EXPECT_TRUE(pressed("gameplay.inspect"_sid));
            EXPECT_FALSE(pressed("gameplay.reload"_sid));
            update();

            // Tap waits only because the key also has a double tap.
            tap(Key::C);
            update(milliseconds(100));
            EXPECT_FALSE(active("gameplay.crouch"_sid));
            update(milliseconds(250));
            EXPECT_TRUE(pressed("gameplay.crouch"_sid));
            EXPECT_FALSE(active("gameplay.roll"_sid));
            update();
            tap(Key::C);
            update(milliseconds(100));
            key(Key::C, true);
            update();
            EXPECT_TRUE(pressed("gameplay.roll"_sid));
            key(Key::C, false);
            update(milliseconds(500));
            EXPECT_FALSE(active("gameplay.crouch"_sid));
            update();

            // The same key must be pressed twice, and walking starts at once.
            tap(Key::A);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).x, -1.0f);
            tap(Key::D);
            update();
            EXPECT_FALSE(active("gameplay.dodge"_sid));
            tap(Key::D);
            update();
            EXPECT_TRUE(pressed("gameplay.dodge"_sid));
            tap(Key::D);
            update();
            EXPECT_FALSE(pressed("gameplay.dodge"_sid));
        }

        TEST_F(InputTest, TogglesButtons) {
            m_input->set_button_mode("gameplay.sprint"_sid, ButtonMode::Toggle);
            tap(Key::LeftShift);
            update();
            EXPECT_TRUE(pressed("gameplay.sprint"_sid));
            update();
            EXPECT_TRUE(active("gameplay.sprint"_sid));
            tap(Key::LeftShift);
            update();
            EXPECT_FALSE(active("gameplay.sprint"_sid));
            EXPECT_TRUE(m_input->is_released("gameplay.sprint"_sid));
            tap(Key::LeftShift);
            update();
            m_input->reset_toggle("gameplay.sprint"_sid);
            update();
            EXPECT_TRUE(m_input->is_released("gameplay.sprint"_sid));
            tap(Key::LeftShift);
            update();
            EXPECT_TRUE(pressed("gameplay.sprint"_sid));
        }

        TEST_F(InputTest, SwitchesActionSets) {
            EXPECT_EQ(m_input->get_cursor_mode(), platform::CursorMode::Captured);
            key(Key::W, true);
            key(Key::LeftShift, true);
            update();
            m_input->push_set("menu"_sid);
            EXPECT_EQ(m_input->get_cursor_mode(), platform::CursorMode::Normal);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
            EXPECT_TRUE(m_input->is_released("gameplay.sprint"_sid));
            key(Key::E, true);
            wheel(1.0f);
            update();
            EXPECT_TRUE(pressed("menu.accept"_sid));
            EXPECT_EQ(m_input->get_axis("menu.scroll"_sid), 1.0f);
            EXPECT_EQ(m_input->get_axis("gameplay.zoom"_sid), 0.0f);

            // The key that closes the menu opens no door, but the player keeps walking.
            m_input->remove_set("menu"_sid);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).y, 1.0f);
            EXPECT_FALSE(active("gameplay.interact"_sid));
            EXPECT_FALSE(active("gameplay.sprint"_sid));
            key(Key::E, false);
            update();
            key(Key::E, true);
            update();
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            key(Key::E, false);
            key(Key::LeftShift, false);

            // The set for debugging takes only its own keys.
            m_input->push_set("debug"_sid);
            EXPECT_EQ(m_input->get_cursor_mode(), platform::CursorMode::Captured);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).y, 1.0f);
            key(Key::E, true);
            tap(Key::R);
            update();
            EXPECT_TRUE(pressed("debug.camera"_sid));
            EXPECT_FALSE(active("gameplay.interact"_sid));
            EXPECT_TRUE(pressed("gameplay.reload"_sid));
        }

        TEST_F(InputTest, IgnoresConsumedEventsAndReleasesEverything) {
            key(Key::E, true, true);
            update();
            EXPECT_FALSE(active("gameplay.interact"_sid));
            key(Key::E, false);
            key(Key::E, true);
            update();
            key(Key::E, false, true);
            update();
            EXPECT_TRUE(m_input->is_released("gameplay.interact"_sid));

            axis(GamepadAxis::LeftX, 1.0f);
            axis(GamepadAxis::LeftTrigger, 1.0f, 0, true);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).x, 1.0f);
            EXPECT_FALSE(active("gameplay.aim"_sid));
            axis(GamepadAxis::LeftTrigger, 0.9f);
            axis(GamepadAxis::LeftX, 0.0f, 0, true);
            update();
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
            EXPECT_FALSE(active("gameplay.aim"_sid));

            for (const EventType type : {EventType::WindowFocusLost, EventType::EventsLost}) {
                key(Key::W, true);
                key(Key::E, true);
                axis(GamepadAxis::RightX, 1.0f);
                update();
                EXPECT_TRUE(active("gameplay.interact"_sid));
                plain(type);
                key(Key::W, false);
                update();
                EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid), Vec2());
                EXPECT_EQ(m_input->get_look("gameplay.look"_sid), Vec2());
                EXPECT_TRUE(m_input->is_released("gameplay.interact"_sid));
                key(Key::E, false);
                axis(GamepadAxis::RightX, 0.0f);
                update();
            }
        }

        TEST_F(InputTest, FollowsTheDevice) {
            plain(EventType::GamepadConnected, 3);
            axis(GamepadAxis::LeftX, 0.3f, 3);
            update();
            EXPECT_EQ(m_input->get_active_device().kind, DeviceKind::KeyboardMouse);
            EXPECT_GT(m_input->get_axis2d("gameplay.move"_sid).x, 0.0f);
            EXPECT_EQ(to_text(m_input->get_binding("gameplay.interact"_sid)), "E");
            axis(GamepadAxis::LeftTrigger, 0.8f, 3);
            update();
            EXPECT_EQ(m_input->get_active_device().kind, DeviceKind::Gamepad);
            EXPECT_TRUE(active("gameplay.aim"_sid));
            EXPECT_EQ(to_text(m_input->get_binding("gameplay.interact"_sid)), "X");
            mouse(2.0f, 1.0f);
            update();
            EXPECT_EQ(m_input->get_active_device().kind, DeviceKind::Gamepad);

            // Another gamepad takes over.
            plain(EventType::GamepadConnected, 1);
            button(GamepadButton::X, true, 1);
            update();
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            EXPECT_FALSE(active("gameplay.aim"_sid));
            plain(EventType::GamepadDisconnected, 3);
            update();
            EXPECT_FALSE(m_input->was_gamepad_lost());
            plain(EventType::GamepadDisconnected, 1);
            update();
            EXPECT_TRUE(m_input->was_gamepad_lost());
            EXPECT_FALSE(active("gameplay.interact"_sid));
            update();
            EXPECT_FALSE(m_input->was_gamepad_lost());

            char buffer[32];
            EXPECT_EQ(m_input->get_display_name(Control::key(Key::Digit1), buffer).value(), "Digit1");
        }

        TEST_F(InputTest, CapturesAndChangesKeys) {
            key(Key::Enter, true);
            ASSERT_TRUE(m_input->begin_capture("gameplay.interact"_sid, 1));
            key(Key::Enter, false);
            key(Key::LeftShift, true);
            key(Key::R, true);
            update();
            EXPECT_TRUE(m_input->is_capturing());
            EXPECT_FALSE(active("gameplay.check_ammo"_sid));
            key(Key::R, false);
            update();
            EXPECT_FALSE(m_input->is_capturing());
            ASSERT_TRUE(m_input->get_capture_result());
            CaptureResult result = *m_input->get_capture_result();
            EXPECT_EQ(to_text(result.binding), "Shift+R");
            EXPECT_EQ(result.conflict, "gameplay.check_ammo"_sid);
            key(Key::LeftShift, false);
            update();
            EXPECT_FALSE(m_input->get_capture_result());

            const StringId interact = "gameplay.interact"_sid;
            EXPECT_EQ(m_input->set_binding(interact, 1, result.binding), StatusCode::InvalidArgument);
            ASSERT_TRUE(m_input->set_binding(interact, 1, result.binding, ConflictRule::Swap));
            EXPECT_EQ(to_text(m_input->get_binding("gameplay.check_ammo"_sid)), "Enter");
            key(Key::LeftShift, true);
            tap(Key::R);
            update();
            EXPECT_TRUE(pressed(interact));
            ASSERT_TRUE(m_input->set_binding(interact, 0, {Control::key(Key::Enter), {}}, ConflictRule::Replace));
            EXPECT_TRUE(m_input->get_binding("gameplay.check_ammo"_sid).empty());

            // Failures change nothing.
            const Binding wheel{{ControlType::MouseWheel, 0}, {}};
            EXPECT_EQ(m_input->set_binding(interact, 0, wheel), StatusCode::InvalidArgument);
            EXPECT_EQ(m_input->set_binding(interact, 2, {Control::key(Key::T), {}}), StatusCode::InvalidArgument);
            EXPECT_EQ(to_text(m_input->get_binding(interact)), "Enter");
            EXPECT_EQ(m_input->begin_capture("menu.accept"_sid), StatusCode::AccessDenied);
            EXPECT_EQ(m_input->begin_capture("gameplay.move"_sid, 0, DeviceKind::Gamepad), StatusCode::InvalidArgument);
            m_input->reset_bindings("keyboard_default"_sid);
            EXPECT_EQ(to_text(m_input->get_binding(interact)), "E");

            ASSERT_TRUE(m_input->begin_capture(interact));
            key(Key::Escape, true);
            update();
            EXPECT_FALSE(m_input->is_capturing());
            EXPECT_FALSE(m_input->get_capture_result());
            ASSERT_TRUE(m_input->begin_capture(interact));
            update(milliseconds(4'900));
            EXPECT_TRUE(m_input->is_capturing());
            update(milliseconds(5'100));
            EXPECT_FALSE(m_input->is_capturing());
        }

        TEST_F(InputTest, SavesOnlyChanges) {
            ASSERT_TRUE(m_input->set_binding("gameplay.interact"_sid, 0, {Control::key(Key::F), {}}));
            ASSERT_TRUE(m_input->set_binding("gameplay.move"_sid, 2, {Control::key(Key::Left), {}}));
            ASSERT_TRUE(
                m_input->set_binding("gameplay.interact"_sid, 0, {Control::gamepad_button(GamepadButton::Y), {}})
            );
            m_input->set_button_mode("gameplay.aim"_sid, ButtonMode::Toggle);
            m_input->save_bindings();
            while (m_input->is_saving()) {
                update();
                std::this_thread::yield();
            }

            EXPECT_TRUE(m_input->get_save_status());
            EXPECT_EQ(
                read_text(PATH),
                "keyboard_default.gameplay.move = W, S, Left, D\n"
                "keyboard_default.gameplay.interact = F, Enter\n"
                "gamepad_default.gameplay.interact = Y\n"
                "gameplay.aim.mode = Toggle\n"
            );

            // An update of the game moves an action that the player has not changed.
            for (TestLoader::Item& item : m_loader.layouts[0].items) {
                item.keys = item.keys == "Shift+R" ? "T" : item.keys;
            }

            start();
            tap(Key::F);
            tap(Key::T);
            key(Key::Left, true);
            update();
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            EXPECT_TRUE(pressed("gameplay.check_ammo"_sid));
            EXPECT_EQ(m_input->get_axis2d("gameplay.move"_sid).x, -1.0f);
            EXPECT_EQ(m_input->get_button_mode("gameplay.aim"_sid), ButtonMode::Toggle);
        }

        TEST_F(InputTest, IgnoresBadLinesOfThePlayer) {
            const std::string text = "\xef\xbb\xbf# Keys\r\n"
                                     "nonsense\n"
                                     "keyboard_default.gameplay.fly_away = F\n"
                                     "keyboard_default.gameplay.interact = Banana\n"
                                     "keyboard_default.gameplay.interact = F, G, H\n"
                                     "keyboard_default.gameplay.move = W, S, MouseWheel, D\n"
                                     "keyboard_default.menu.accept = F\n"
                                     "gameplay.aim.mode = Sometimes\n"
                                     "gameplay.move.mode = Toggle\n"
                                     "keyboard_default.gameplay.sprint = C\n"
                                     "keyboard_default.gameplay.reload =\n";
            ASSERT_TRUE(m_files.write_file(PATH, std::as_bytes(Span<const char>(text))));
            start();
            EXPECT_EQ(to_text(m_input->get_binding("gameplay.interact"_sid)), "E");
            EXPECT_EQ(to_text(m_input->get_binding("gameplay.sprint"_sid)), "C");
            EXPECT_EQ(to_text(m_input->get_binding("menu.accept"_sid)), "E");
            EXPECT_TRUE(m_input->get_binding("gameplay.reload"_sid).empty());
#if WG_ENABLE_NON_RETAIL
            for (const char* const part :
                 {":2: ", ":3: ", ":4: ", ":5: ", ":6: ", ":7: ", ":8: ", ":9: ", "fires both"}) {
                EXPECT_TRUE(has_log(part)) << part;
            }
#endif
        }

        TEST_F(InputTest, RejectsBadFiles) {
            std::vector<TestLoader::Item>& items = m_loader.layouts[0].items;
            items.push_back({"menu.scroll", "Q"});
            items.push_back({"gameplay.flashlight", "Shift+R"});
            items.push_back({"gameplay.interact", "F"});
            m_loader.layouts.push_back({"gamepad_default", DeviceKind::Gamepad, {}});
            InputSystem input(m_allocator, m_files, *m_io, *m_settings);
            EXPECT_EQ(input.initialize({.loader = &m_loader}), StatusCode::InvalidArgument);
            for (const char* const part :
                 {"'menu.scroll' cannot use 'Q'",
                  "'Shift+R' fires both 'gameplay.check_ammo' and 'gameplay.flashlight'",
                  "'gameplay.interact' has too many bindings",
                  "layout 'gamepad_default' exists twice"}) {
                EXPECT_TRUE(has_log(part)) << part;
            }
        }

        TEST_F(InputTest, WorksWithoutAllocationsBesideAnotherObject) {
            TestLoader  loader;
            InputSystem other(m_allocator, m_files, *m_io, *m_settings);
            ASSERT_TRUE(other.initialize({.loader = &loader, .player_file = {}}));
            other.push_set("menu"_sid);

            const u64     sequence = memory::get_allocation_sequence();
            const auto    begin    = platform::Clock::now();
            constexpr u32 FRAMES   = 1'000;
            for (u32 i = 0; i < FRAMES; ++i) {
                key(Key::W, i % 2 == 0);
                key(Key::R, i % 3 == 0);
                mouse(1.0f, 1.0f);
                axis(GamepadAxis::LeftX, static_cast<f32>(i % 10) * 0.1f);
                update();
            }

            const f64 time = std::chrono::duration<f64, std::micro>(platform::Clock::now() - begin).count();
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
            std::printf("[ MEASURE  ] frame with 4 events and 21 actions: %.2f us\n", time / FRAMES);

            tap(Key::E);
            update();
            other.update(milliseconds(10), m_now);
            EXPECT_TRUE(pressed("gameplay.interact"_sid));
            EXPECT_FALSE(other.is_active("menu.accept"_sid));
        }

    } // namespace

} // namespace wmoge::input
