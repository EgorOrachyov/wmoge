// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/debug_menu.hpp>

#include <gtest/gtest.h>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/memory/allocation_tracker.hpp>
    #include <wmoge/core/memory/system_allocator.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/core_services.hpp>
    #include <wmoge/di/service_container.hpp>
    #include <wmoge/di/service_lifecycle.hpp>
    #include <wmoge/di/service_registry.hpp>

    #include <functional>
    #include <limits>
    #include <string>
    #include <vector>

namespace wmoge::debug_ui {

    namespace {

        using platform::EventType;
        using platform::GamepadButton;
        using platform::Key;

        enum class Quality : u8 {
            Low,
            High,
            Count,
        };

        [[nodiscard]] constexpr StringView to_string(Quality quality) noexcept {
            return quality == Quality::Low ? "Low" : "High";
        }

        WG_TWEAKABLE(f32, AMOUNT, 0.5f, 0.0f, 1.0f);
        WG_TWEAKABLE(Vec2, SIZE, Vec2(1.0f, 2.0f), 0.0f, 4.0f);
        WG_TWEAKABLE(Quality, QUALITY, Quality::High);
        WG_TWEAKABLE(i32, OFFSET, -3, -10, 10);

        struct TestPanel {
            void draw_debug_panel(DebugPanel& panel) {
                ++run_count;
                draw(panel);
            }

            std::function<void(DebugPanel&)> draw      = [](DebugPanel&) {};
            u32                              run_count = 0;
        };

        class DebugMenuTest : public testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(m_menu.initialize());
                m_menu.set_viewport(1280, 720);
            }

            bool send(EventType type, Key key, bool has_shift = false) {
                platform::Event event{};
                event.type = type;
                event.key  = {.key = key, .modifiers = {}};
                if (has_shift) {
                    event.key.modifiers = platform::KeyModifier::Shift;
                }

                return m_menu.process(event);
            }

            bool press(Key key, bool has_shift = false) { return send(EventType::KeyPressed, key, has_shift); }

            bool press(GamepadButton button, bool is_pressed = true) {
                platform::Event event{};
                event.type           = EventType::GamepadButtonChanged;
                event.gamepad_button = {.gamepad = 0, .button = button, .is_pressed = is_pressed};
                return m_menu.process(event);
            }

            void type(StringView text) {
                for (const char c : text) {
                    platform::Event event{};
                    event.type = EventType::TextEntered;
                    event.text = static_cast<char32_t>(c);
                    EXPECT_TRUE(m_menu.process(event));
                }
            }

            /** @brief Press keys, each followed by a frame. */
            void use(std::initializer_list<Key> keys) {
                for (const Key key : keys) {
                    press(key);
                    m_menu.update(0.016f);
                }
            }

            /** @brief Return the lines of the menu, or of the pinned panels at the right side, without outer spaces. */
            [[nodiscard]] std::vector<std::string> get_lines(bool is_pinned = false) const {
                std::vector<std::string> lines(45);
                for (const DebugQuad& quad : m_menu.get_quads()) {
                    const u32 x = quad.position & 0xFFFF;
                    const u32 y = quad.position >> 16;
                    if (!quad.glyph || (x >= 640) != is_pinned) {
                        continue;
                    }

                    std::string& line   = lines[(y - 8) / 16];
                    const u32    column = (x - (is_pinned ? 1280 - 520 : 8)) / 8 - 1;
                    line.resize(std::max<usize>(line.size(), column + 1), ' ');
                    line[column] = static_cast<char>(quad.glyph);
                }

                while (!lines.empty() && lines.back().empty()) {
                    lines.pop_back();
                }

                return lines;
            }

            /** @brief Return the highlighted line. */
            [[nodiscard]] std::string get_selected() const {
                constexpr u32 SELECTED = 0xF0905828;
                for (const DebugQuad& quad : m_menu.get_quads()) {
                    if (!quad.glyph && quad.color == SELECTED) {
                        return get_lines()[((quad.position >> 16) - 8) / 16];
                    }
                }

                return {};
            }

            /** @brief Return the value shown at the right of a label. */
            [[nodiscard]] std::string get_value(StringView label) const {
                for (const std::string& line : get_lines()) {
                    if (line.starts_with(label) && line.size() > 33) {
                        return line.substr(33);
                    }
                }

                return {};
            }

            /** @brief Add one panel and open it. */
            void show(TestPanel& panel) {
                ASSERT_TRUE(m_menu.add_panel("Test", panel));
                use({Key::F1, Key::Enter});
                m_menu.update(0.016f);
                ASSERT_EQ(get_lines()[0], "Test");
            }

        protected:
            SystemAllocator m_allocator;
            DebugMenu       m_menu{m_allocator};
        };

        TEST_F(DebugMenuTest, ChecksNamesAndCapacity) {
            TestPanel panel;
            for (const StringView name : {"", "/A", "A/", "A//B"}) {
                EXPECT_EQ(m_menu.add_panel(name, panel), StatusCode::InvalidArgument) << name;
            }

            EXPECT_EQ(m_menu.add_panel(std::string(64, 'a'), panel), StatusCode::InvalidArgument);
            EXPECT_TRUE(m_menu.add_panel("A/B", panel));
            EXPECT_EQ(m_menu.add_panel("A/B", panel), StatusCode::InvalidArgument);

            DebugMenu small(m_allocator);
            ASSERT_TRUE(small.initialize({.max_panels = 1}));
            EXPECT_TRUE(small.add_panel("A", panel));
            EXPECT_EQ(small.add_panel("B", panel), StatusCode::OutOfCapacity);
        }

        TEST_F(DebugMenuTest, MovesThroughSubmenus) {
            TestPanel first, second, third;
            ASSERT_TRUE(m_menu.add_panel("Render/Views", first));
            ASSERT_TRUE(m_menu.add_panel("Assets", second));
            ASSERT_TRUE(m_menu.add_panel("Render/GPU/Memory", third));
            m_menu.update(0.0f);
            EXPECT_TRUE(m_menu.get_quads().empty());

            use({Key::F1});
            const auto lines = get_lines();
            ASSERT_EQ(lines.size(), 4u);
            EXPECT_EQ(lines[0], "Debug menu");
            EXPECT_EQ(lines[1], "Assets");
            EXPECT_EQ(lines[2], "Render >");
            EXPECT_EQ(get_selected(), "Assets");

            use({Key::Down});
            EXPECT_EQ(get_selected(), "Render >");
            use({Key::Down});
            EXPECT_EQ(get_selected(), "Render >");
            use({Key::Enter});
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[0], "Render");
            EXPECT_EQ(get_lines()[1], "GPU >");
            EXPECT_EQ(get_lines()[2], "Views");
            use({Key::Down, Key::Enter});
            EXPECT_EQ(first.run_count, 0u);
            m_menu.update(0.0f);
            EXPECT_EQ(first.run_count, 1u);
            EXPECT_EQ(get_lines()[0], "Render/Views");

            // Going back selects the previous entry.
            use({Key::Escape});
            EXPECT_EQ(get_selected(), "Views");
            use({Key::Escape});
            EXPECT_EQ(get_selected(), "Render >");
            use({Key::Escape});
            EXPECT_FALSE(m_menu.is_open());
            EXPECT_TRUE(m_menu.get_quads().empty());
            EXPECT_EQ(second.run_count, 0u);
            EXPECT_EQ(third.run_count, 0u);
        }

        TEST_F(DebugMenuTest, LeavesRemovedPanel) {
            TestPanel first, second;
            ASSERT_TRUE(m_menu.add_panel("Other", second));
            ASSERT_TRUE(m_menu.add_panel("A/One", first));
            ASSERT_TRUE(m_menu.add_panel("A/Two", first));
            use({Key::F1, Key::Enter, Key::Enter});
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[0], "A/One");
            m_menu.remove_panels(first);
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[0], "Debug menu");
            EXPECT_EQ(get_lines()[1], "Other");
            EXPECT_TRUE(m_menu.add_panel("A/One", second));
        }

        TEST_F(DebugMenuTest, ShowsTextAndValues) {
            TestPanel panel;
            panel.draw = [](DebugPanel& out) {
                out.heading("Loading");
                out.text("{} of {} files, \xc3\xa9 50%", 3, 7);
                out.value("Name", "level");
                out.value("Count", 12u);
                out.value("Time", "{:.2f} ms", 1.234f);
                out.text("{}", std::string(300, 'x').c_str());
                out.value(std::string(50, 'y').c_str(), 1);
            };
            show(panel);
            const auto lines = get_lines();
            EXPECT_EQ(lines[1], "Loading");
            EXPECT_EQ(lines[2], "3 of 7 files, ? 50%");
            EXPECT_EQ(get_value("Name"), "level");
            EXPECT_EQ(get_value("Count"), "12");
            EXPECT_EQ(get_value("Time"), "1.23 ms");
            EXPECT_EQ(lines[6], "(too long)");
            EXPECT_EQ(lines[7], std::string(32, 'y') + " 1");
        }

        TEST_F(DebugMenuTest, ControlsChangeValuesInTheSameFrame) {
            bool      is_on   = false;
            f32       amount  = 0.5f;
            u32       count   = 5;
            u32       choice  = 0;
            Quality   quality = Quality::Low;
            u32       pressed = 0;
            u32       changes = 0;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                changes += out.checkbox("On", is_on);
                changes += out.slider("Amount", amount, 0.0f, 1.0f);
                changes += out.slider("Count", count, 1, 10);
                const StringView names[] = {"One", "Two", "Three"};
                changes += out.select("Choice", choice, names);
                changes += out.select("Quality", quality);
                pressed += out.button("Go");
            };
            show(panel);
            EXPECT_EQ(get_value("On"), "[ ]");
            use({Key::Enter});
            EXPECT_TRUE(is_on);
            EXPECT_EQ(get_value("On"), "[x]");

            use({Key::Down, Key::Right});
            EXPECT_EQ(amount, 0.51f);
            EXPECT_EQ(get_value("Amount"), "0.51");
            press(Key::Left, true);
            m_menu.update(0.0f);
            EXPECT_EQ(amount, 0.41f);

            // Commands of one frame are spread over the next ones and never reach another control.
            press(Key::Down);
            press(Key::Right);
            press(Key::Right);
            press(Key::Down);
            press(Key::Left);
            for (int i = 0; i < 3; ++i) {
                m_menu.update(0.0f);
            }

            EXPECT_EQ(count, 7u);
            EXPECT_EQ(choice, 2u);
            EXPECT_EQ(get_value("Choice"), "Three");
            use({Key::Right});
            EXPECT_EQ(choice, 0u);
            use({Key::Down, Key::Right});
            EXPECT_EQ(quality, Quality::High);
            EXPECT_EQ(changes, 8u);
            use({Key::Down, Key::Right});
            EXPECT_EQ(pressed, 0u);
            use({Key::Enter});
            EXPECT_EQ(pressed, 1u);
        }

        TEST_F(DebugMenuTest, StepsStopAtLimits) {
            i64       wide    = std::numeric_limits<i64>::min() + 5;
            u64       natural = 3;
            f64       real    = 0.05;
            i8        small   = 126;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.slider("Wide", wide, std::numeric_limits<i64>::min(), std::numeric_limits<i64>::max());
                out.slider("Natural", natural, 1, 5'000);
                out.slider("Real", real, -0.1, 0.1);
                out.slider("Small", small, -128, 127);
            };
            show(panel);
            use({Key::Left});
            EXPECT_EQ(wide, std::numeric_limits<i64>::min());
            use({Key::Right});
            EXPECT_GT(wide, std::numeric_limits<i64>::min());
            use({Key::Down, Key::Right});
            EXPECT_EQ(natural, 13u);
            use({Key::Left, Key::Left});
            EXPECT_EQ(natural, 1u);
            use({Key::Down, Key::Right});
            EXPECT_EQ(real, 0.051);
            for (int i = 0; i < 6; ++i) {
                press(Key::Right, true);
                m_menu.update(0.0f);
            }

            EXPECT_EQ(real, 0.1);
            use({Key::Down, Key::Right, Key::Right});
            EXPECT_EQ(small, 127);
        }

        TEST_F(DebugMenuTest, TypesNumbers) {
            f32       amount = 0.5f;
            i32       offset = 1;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.slider("Amount", amount, 0.0f, 1.0f);
                out.slider("Offset", offset, -10, 10);
            };
            show(panel);
            const auto enter = [&](StringView text) {
                use({Key::Enter});
                type(text);
                m_menu.update(0.0f);
                use({Key::Enter});
            };
            use({Key::Enter});
            type("0.1257");
            use({Key::Backspace});
            EXPECT_EQ(get_value("Amount"), "0.125_");
            EXPECT_EQ(amount, 0.5f);
            use({Key::Enter});
            EXPECT_EQ(amount, 0.125f);
            enter("7");
            EXPECT_EQ(amount, 1.0f);
            enter("1.2.3");
            enter("");
            enter("-");
            EXPECT_EQ(amount, 1.0f);

            // Escape and moving away keep the old value.
            use({Key::Enter});
            type("0.3");
            use({Key::Escape});
            EXPECT_EQ(get_value("Amount"), "1");
            EXPECT_EQ(get_lines()[0], "Test");
            use({Key::Down});
            enter("-4");
            EXPECT_EQ(offset, -4);
            enter("99999999999999999999");
            EXPECT_EQ(offset, -4);
        }

        TEST_F(DebugMenuTest, ChangesAndExportsTweakables) {
            TestPanel panel;
            panel.draw = [](DebugPanel& out) {
                out.tweakable(AMOUNT);
                out.tweakable(SIZE);
                out.tweakable(QUALITY);
                out.tweakable(OFFSET);
            };
            show(panel);
            char text[512];
            EXPECT_EQ(m_menu.format_changed_tweakables(text), "");
            use({Key::Right, Key::Down, Key::Down, Key::Left, Key::Down, Key::Right, Key::Down, Key::Left});
            EXPECT_EQ(AMOUNT * 1.0f, 0.51f);
            EXPECT_EQ(get_value("SIZE.y"), "1.99");
            EXPECT_EQ(Vec2(SIZE).x, 1.0f);
            EXPECT_TRUE(QUALITY == Quality::Low);
            EXPECT_EQ(
                m_menu.format_changed_tweakables(text),
                "# AMOUNT = 0.51, was 0.5\n"
                "# SIZE = 1, 1.99, was 1, 2\n"
                "# QUALITY = Low, was High\n"
                "# OFFSET = -4, was -3\n"
            );
            EXPECT_EQ(m_menu.format_changed_tweakables(Span<char>(text).first(8)), "# AMOUNT");

            use({Key::Right, Key::Up, Key::Right, Key::Up, Key::Right});
            EXPECT_EQ(m_menu.format_changed_tweakables(text), "# AMOUNT = 0.51, was 0.5\n");
        }

        TEST_F(DebugMenuTest, DecidesWhoReceivesInput) {
            TestPanel panel;
            ASSERT_TRUE(m_menu.add_panel("Test", panel));
            platform::Event mouse{};
            mouse.type   = EventType::MouseRawMoved;
            mouse.motion = {};
            platform::Event stick{};
            stick.type                 = EventType::GamepadAxisChanged;
            stick.gamepad_axis         = {.gamepad = 0, .axis = platform::GamepadAxis::LeftX, .value = 1.0f};
            const auto expect_consumed = [&](bool is_consumed) {
                EXPECT_EQ(press(Key::W), is_consumed);
                EXPECT_EQ(send(EventType::KeyRepeated, Key::W), is_consumed);
                EXPECT_EQ(press(GamepadButton::Start), is_consumed);
                EXPECT_EQ(m_menu.process(mouse), is_consumed);
                EXPECT_EQ(m_menu.process(stick), is_consumed);
                EXPECT_FALSE(send(EventType::KeyReleased, Key::W));
                EXPECT_FALSE(press(GamepadButton::Start, false));
                platform::Event window{};
                window.type = EventType::WindowFocusLost;
                EXPECT_FALSE(m_menu.process(window));
            };
            expect_consumed(false);
            EXPECT_TRUE(press(Key::F1));
            EXPECT_TRUE(m_menu.has_taken_control());
            expect_consumed(true);
            EXPECT_FALSE(m_menu.has_taken_control());

            // The game plays on while the menu stays visible.
            EXPECT_TRUE(press(Key::Tab));
            EXPECT_FALSE(m_menu.has_control());
            expect_consumed(false);
            m_menu.update(0.0f);
            EXPECT_FALSE(m_menu.get_quads().empty());
            EXPECT_EQ(get_selected(), "");
            EXPECT_TRUE(press(Key::F1));
            EXPECT_TRUE(m_menu.has_taken_control());
            EXPECT_TRUE(press(Key::F1));
            EXPECT_FALSE(m_menu.is_open());
            EXPECT_FALSE(m_menu.has_taken_control());
        }

        TEST_F(DebugMenuTest, WorksWithGamepad) {
            f32       amount = 0.5f;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.text("Text");
                out.slider("Amount", amount, 0.0f, 1.0f);
                out.button("Go");
            };
            ASSERT_TRUE(m_menu.add_panel("Test", panel));
            EXPECT_FALSE(press(GamepadButton::RightStick));
            EXPECT_FALSE(press(GamepadButton::RightStick, false));
            EXPECT_FALSE(press(GamepadButton::Back));
            EXPECT_TRUE(press(GamepadButton::RightStick));
            EXPECT_TRUE(m_menu.has_taken_control());
            press(GamepadButton::Back, false);
            m_menu.update(0.0f);
            press(GamepadButton::A);
            m_menu.update(0.0f);
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[0], "Test");

            // A held direction repeats after a pause.
            press(GamepadButton::DpadRight);
            m_menu.update(0.1f);
            EXPECT_EQ(amount, 0.51f);
            m_menu.update(0.1f);
            EXPECT_EQ(amount, 0.51f);
            m_menu.update(0.35f);
            EXPECT_EQ(amount, 0.52f);
            m_menu.update(0.06f);
            EXPECT_EQ(amount, 0.53f);
            press(GamepadButton::DpadRight, false);
            m_menu.update(1.0f);
            EXPECT_EQ(amount, 0.53f);
            press(GamepadButton::RightShoulder);
            press(GamepadButton::DpadLeft);
            m_menu.update(0.0f);
            EXPECT_EQ(amount, 0.43f);

            press(GamepadButton::B);
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[0], "Debug menu");
            EXPECT_TRUE(press(GamepadButton::Y));
            EXPECT_FALSE(m_menu.has_control());
            EXPECT_FALSE(press(GamepadButton::A));
        }

        TEST_F(DebugMenuTest, PinnedPanelsStayVisible) {
            bool      is_on = false;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.checkbox("On", is_on);
                out.value("Frame", 16);
            };
            show(panel);
            use({Key::P});
            EXPECT_EQ(get_lines()[0], "Test (pinned)");
            EXPECT_TRUE(get_lines(true).empty());
            const u32 run_count = panel.run_count;
            m_menu.update(0.0f);
            EXPECT_EQ(panel.run_count, run_count + 1);

            // Its controls cannot be used from outside.
            use({Key::Escape, Key::Enter});
            EXPECT_FALSE(is_on);
            use({Key::F1});
            EXPECT_TRUE(get_lines().empty());
            const auto lines = get_lines(true);
            ASSERT_EQ(lines.size(), 3u);
            EXPECT_EQ(lines[0], "Test");
            EXPECT_TRUE(lines[2].starts_with("Frame"));
            use({Key::F1, Key::P, Key::F1});
            EXPECT_TRUE(m_menu.get_quads().empty());
        }

        TEST_F(DebugMenuTest, ScrollsToSelectionAndText) {
            bool      values[60]{};
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.heading("First");
                for (int i = 0; i < 60; ++i) {
                    char label[16];
                    out.checkbox(format_to(label, "Value {}", i), values[i]);
                }

                out.text("Last 1");
                out.text("Last 2");
            };
            show(panel);
            EXPECT_EQ(get_lines()[1], "First");
            for (int i = 0; i < 59; ++i) {
                press(Key::Down);
            }

            m_menu.update(0.0f);
            m_menu.update(0.0f);
            EXPECT_TRUE(get_selected().starts_with("Value 59"));
            use({Key::Down, Key::Down, Key::Down, Key::Down});
            m_menu.update(0.0f);
            const auto lines = get_lines();
            EXPECT_EQ(lines[lines.size() - 2], "Last 2");
            EXPECT_TRUE(get_selected().starts_with("Value 59"));
            for (int i = 0; i < 59; ++i) {
                press(Key::Up);
            }

            m_menu.update(0.0f);
            m_menu.update(0.0f);
            EXPECT_EQ(get_lines()[1], "First");
            EXPECT_TRUE(get_selected().starts_with("Value 0"));
        }

        TEST_F(DebugMenuTest, EnlargesLettersAndLimitsQuads) {
            TestPanel panel;
            panel.draw = [](DebugPanel& out) {
                for (int i = 0; i < 40; ++i) {
                    out.text("abcdefghij");
                }
            };
            DebugMenu small(m_allocator);
            ASSERT_TRUE(small.initialize({.max_quads = 100}));
            ASSERT_TRUE(small.add_panel("Test", panel));
            small.set_viewport(3840, 2160, 2.0f);
            platform::Event event{};
            event.type = EventType::KeyPressed;
            event.key  = {.key = Key::F1, .modifiers = {}};
            small.process(event);
            small.update(0.0f);
            ASSERT_FALSE(small.get_quads().empty());
            EXPECT_EQ(small.get_quads()[1].size, 16u | (32u << 16));
            event.key.key = Key::Enter;
            small.process(event);
            for (int i = 0; i < 3; ++i) {
                small.update(0.0f);
                EXPECT_LE(small.get_quads().size(), 100u);
            }

            EXPECT_EQ(small.get_quads().size(), 100u);

            // Letters shrink to fit a panel into a small image.
            small.set_viewport(960, 540, 3.0f);
            small.update(0.0f);
            EXPECT_EQ(small.get_quads()[1].size, 8u | (16u << 16));

            // A tiny image must not cause an overflow.
            small.set_viewport(1, 1);
            small.update(0.0f);
        }

        TEST_F(DebugMenuTest, AllocatesNothingInFrames) {
            f32       amount = 0.5f;
            TestPanel panel;
            panel.draw = [&](DebugPanel& out) {
                out.value("Count", 1);
                out.slider("Amount", amount, 0.0f, 1.0f);
                out.tweakable(AMOUNT);
            };
            ASSERT_TRUE(m_menu.add_panel("A/Test", panel));
            const u64 sequence = memory::get_allocation_sequence();
            for (const Key key :
                 {Key::F1, Key::Enter, Key::Enter, Key::Right, Key::Enter, Key::Escape, Key::P, Key::F1}) {
                press(key);
                m_menu.update(0.016f);
            }

            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }

        /** @brief Service that shows a panel, as modules write it. */
        class PanelService {
        public:
            explicit PanelService(DebugMenu& menu) noexcept
                : m_menu(menu) {}

            Status initialize() { return m_menu.add_panel("Service", *this); }
            void shutdown() { m_menu.remove_panels(*this); }
            void draw_debug_panel(DebugPanel& panel) { panel.text("Hello"); }

        private:
            DebugMenu& m_menu;
        };

    } // namespace

} // namespace wmoge::debug_ui

template<>
struct wmoge::di::ServiceTraits<wmoge::debug_ui::PanelService> {
    static constexpr StringView NAME = "debug_ui_test.panel_service";
};

namespace wmoge::debug_ui {

    namespace {

        TEST(DebugUiServices, ConnectsPanelsToMenu) {
            SystemAllocator     allocator;
            di::ServiceRegistry registry(allocator);
            ASSERT_TRUE(registry.initialize({}));
            registry.bind<Allocator>().to_instance(allocator);
            register_services(registry);
            registry.bind<PanelService>().to_self().with<DebugMenu>().lifecycle();
            registry.require<PanelService>();
            registry.require<DebugMenu>();
            di::ServiceContainer container(allocator);
            ASSERT_TRUE(container.construct(registry));
            di::ServiceLifecycle lifecycle(allocator);
            ASSERT_TRUE(lifecycle.initialize(registry, container));
            PanelService other(container.get<DebugMenu>());
            EXPECT_EQ(other.initialize(), StatusCode::InvalidArgument); // The name is used.
        }

    } // namespace

} // namespace wmoge::debug_ui

#endif
