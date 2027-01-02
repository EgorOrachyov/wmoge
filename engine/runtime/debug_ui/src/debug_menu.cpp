// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/debug_menu.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/format.hpp>
    #include <wmoge/core/try.hpp>

    #include <algorithm>
    #include <cmath>

    #include "style_internal.hpp"

namespace wmoge::debug_ui {

    using platform::EventType;
    using platform::GamepadButton;
    using platform::Key;

    namespace {

        constexpr usize MAX_CHANGED     = 256;
        constexpr usize MAX_INPUTS      = 64;
        constexpr f32   REPEAT_DELAY    = 0.4f; ///< Seconds until a held direction repeats.
        constexpr f32   REPEAT_INTERVAL = 0.05f;
        constexpr u32   MARGIN          = 8; ///< Pixels around a panel, enlarged like the letters.
        constexpr u32   MAX_IMAGE_SIZE  = 0xFFFF;
        constexpr char  FIRST_LETTER    = '!';
        constexpr char  LAST_LETTER     = '~';

        [[nodiscard]] constexpr u32 pack(u32 low, u32 high) noexcept {
            return low | (high << 16);
        }

        /** @brief Names of submenus and panels are separated by single slashes. */
        [[nodiscard]] bool is_valid_name(StringView name) noexcept {
            return !name.empty() && name.size() <= DebugMenu::MAX_NAME_SIZE && !name.starts_with('/')
                   && !name.ends_with('/') && name.find("//") == StringView::npos;
        }

        /** @brief Return the submenu of a panel or submenu, empty for the main menu. */
        [[nodiscard]] StringView get_parent(StringView path) noexcept {
            const usize slash = path.rfind('/');
            return slash == StringView::npos ? StringView() : path.substr(0, slash);
        }

        /** @brief Return the part of a path below a submenu, or nothing if it is not inside. */
        [[nodiscard]] StringView get_rest(StringView path, StringView folder) noexcept {
            if (folder.empty()) {
                return path;
            }

            return path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/'
                       ? path.substr(folder.size() + 1)
                       : StringView();
        }

    } // namespace

    Status DebugMenu::initialize(const DebugMenuDesc& desc) noexcept {
        m_max_panels = desc.max_panels;
        m_max_quads  = desc.max_quads;
        WG_TRY(m_panels.try_reserve(desc.max_panels, WG_ALLOC_META("debug panels")));
        WG_TRY(m_quads.try_reserve(desc.max_quads, WG_ALLOC_META("debug quads")));
        WG_TRY(m_changed.try_reserve(MAX_CHANGED, WG_ALLOC_META("changed tweakables")));
        return m_inputs.try_reserve(MAX_INPUTS, WG_ALLOC_META("input of the debug menu"));
    }

    void DebugMenu::shutdown() noexcept {
        WG_ASSERT(m_panels.empty(), "A service has not removed its panel");
        m_panels.release();
        m_quads.release();
        m_changed.release();
        m_inputs.release();
    }

    // Panels

    Status DebugMenu::add_panel(StringView name, void* owner, Draw draw) noexcept {
        WG_VERIFY(!m_is_updating, "Panels cannot add panels");
        if (!is_valid_name(name) || find_panel(name)) {
            return StatusCode::InvalidArgument;
        }

        if (m_panels.size() >= m_max_panels) {
            return StatusCode::OutOfCapacity;
        }

        // Sorting makes the menu independent of the order of the services.
        const auto position =
            std::ranges::find_if(m_panels, [&](const Panel& panel) { return panel.name.view() > name; });
        const auto index = position - m_panels.begin();
        m_panels.push_back({.name = Name(name), .owner = owner, .draw = draw});
        std::rotate(m_panels.begin() + index, m_panels.end() - 1, m_panels.end());
        return StatusCode::Ok;
    }

    void DebugMenu::remove_owner(const void* owner) noexcept {
        WG_VERIFY(!m_is_updating, "Panels cannot remove panels");
        const auto end =
            std::remove_if(m_panels.begin(), m_panels.end(), [&](const Panel& panel) { return panel.owner == owner; });
        while (m_panels.end() != end) {
            m_panels.pop_back();
        }
    }

    DebugMenu::Panel* DebugMenu::find_panel(StringView name) noexcept {
        const auto panel =
            std::ranges::find_if(m_panels, [&](const Panel& candidate) { return candidate.name.view() == name; });
        return panel == m_panels.end() ? nullptr : &*panel;
    }

    void DebugMenu::set_viewport(u32 width, u32 height, f32 scale) noexcept {
        m_width  = std::min(width, MAX_IMAGE_SIZE);
        m_height = std::min(height, MAX_IMAGE_SIZE);
        // Whole numbers keep the letters sharp. A panel must fit into small windows of dense displays.
        const u32 max_scale = std::max(m_width / (style::COLUMNS * style::LETTER_WIDTH + 2 * MARGIN), 1u);
        m_scale             = std::min(static_cast<u32>(std::clamp(std::round(scale), 1.0f, 8.0f)), max_scale);
    }

    // Input

    bool DebugMenu::process(const platform::Event& event) noexcept {
        m_has_taken_control    = false;
        const bool has_control = m_state == State::Control;
        switch (event.type) {
            case EventType::KeyPressed:
            case EventType::KeyRepeated:
                return process_key(event.key, event.type == EventType::KeyRepeated) || has_control;
            case EventType::TextEntered:
                if (has_control && event.text < 0x80) {
                    press(DebugCommand::Text, false, static_cast<char>(event.text));
                }

                return has_control;
            case EventType::MouseMoved:
            case EventType::MouseRawMoved:
            case EventType::MouseButtonPressed:
            case EventType::MouseWheel:
            case EventType::GamepadAxisChanged:
                return has_control;
            case EventType::GamepadButtonChanged:
                process_gamepad(event.gamepad_button.button, event.gamepad_button.is_pressed);
                // A button that gave control to the game or closed the menu must not reach the game either.
                return event.gamepad_button.is_pressed && (has_control || m_state == State::Control);
            case EventType::GamepadDisconnected:
            case EventType::WindowFocusLost:
            case EventType::EventsLost:
                reset_held();
                return false;
            default:
                return false;
        }
    }

    bool DebugMenu::process_key(const platform::KeyEvent& key, bool is_repeated) noexcept {
        if (key.key == Key::F1) {
            if (!is_repeated) {
                switch_menu();
            }

            return true;
        }

        if (m_state != State::Control) {
            return false;
        }

        const bool is_fast = key.modifiers.has(platform::KeyModifier::Shift);
        switch (key.key) {
            case Key::Up:
                press(DebugCommand::Previous);
                break;
            case Key::Down:
                press(DebugCommand::Next);
                break;
            case Key::Left:
                press(DebugCommand::Decrease, is_fast);
                break;
            case Key::Right:
                press(DebugCommand::Increase, is_fast);
                break;
            case Key::Backspace:
                press(DebugCommand::Erase);
                break;
            default:
                break;
        }

        if (is_repeated) {
            return true;
        }

        switch (key.key) {
            case Key::Enter:
            case Key::KeypadEnter:
                press(DebugCommand::Accept);
                break;
            case Key::Escape:
                press(DebugCommand::Back);
                break;
            case Key::P:
                press(DebugCommand::Pin);
                break;
            case Key::Tab:
                set_state(State::Watch);
                break;
            default:
                break;
        }

        return true;
    }

    void DebugMenu::process_gamepad(GamepadButton button, bool is_pressed) noexcept {
        if (button == GamepadButton::Back) {
            m_is_back_held = is_pressed;
        } else if (button == GamepadButton::RightShoulder) {
            m_is_fast_held = is_pressed;
        }

        if (button == GamepadButton::RightStick && is_pressed && m_is_back_held) {
            switch_menu();
            return;
        }

        const DebugCommand direction = button == GamepadButton::DpadUp      ? DebugCommand::Previous
                                       : button == GamepadButton::DpadDown  ? DebugCommand::Next
                                       : button == GamepadButton::DpadLeft  ? DebugCommand::Decrease
                                       : button == GamepadButton::DpadRight ? DebugCommand::Increase
                                                                            : DebugCommand::None;
        if (!is_pressed) {
            m_held = direction == m_held ? DebugCommand::None : m_held;
            return;
        }

        if (m_state != State::Control) {
            return;
        }

        if (direction != DebugCommand::None) {
            m_held        = direction;
            m_repeat_time = REPEAT_DELAY;
            press(direction, m_is_fast_held);
        } else if (button == GamepadButton::A) {
            press(DebugCommand::Accept);
        } else if (button == GamepadButton::B) {
            press(DebugCommand::Back);
        } else if (button == GamepadButton::X) {
            press(DebugCommand::Pin);
        } else if (button == GamepadButton::Y) {
            set_state(State::Watch);
        }
    }

    void DebugMenu::press(DebugCommand command, bool is_fast, char text) noexcept {
        if (m_inputs.size() < MAX_INPUTS) {
            m_inputs.push_back({.command = command, .is_fast = is_fast, .text = text});
        }
    }

    void DebugMenu::switch_menu() noexcept {
        set_state(m_state == State::Control ? State::Closed : State::Control);
    }

    void DebugMenu::set_state(State state) noexcept {
        m_state             = state;
        m_has_taken_control = state == State::Control;
        m_is_editing        = false;
        m_held              = DebugCommand::None;
        m_inputs.clear();
    }

    void DebugMenu::reset_held() noexcept {
        m_is_back_held = false;
        m_is_fast_held = false;
        m_held         = DebugCommand::None;
    }

    // Navigation

    void DebugMenu::repeat_held(f32 delta_time) noexcept {
        if (m_held == DebugCommand::None) {
            return;
        }

        // At most one step per frame, so a slow frame does not jump.
        m_repeat_time -= delta_time;
        if (m_repeat_time <= 0.0f) {
            m_repeat_time = REPEAT_INTERVAL;
            press(m_held, m_is_fast_held);
        }
    }

    DebugMenu::Input DebugMenu::take_input() noexcept {
        // Moves need only the last layout. Everything else goes to the panel or changes the page, so it ends the frame.
        Input result;
        usize count = 0;
        while (count < m_inputs.size() && result.command == DebugCommand::None) {
            const Input input = m_inputs[count++];
            if (m_is_editing) {
                if (input.command == DebugCommand::Text) {
                    m_edit.try_push_back(input.text);
                } else if (input.command == DebugCommand::Erase && !m_edit.empty()) {
                    m_edit.assign(FixedString<31>(m_edit.view().substr(0, m_edit.size() - 1)));
                } else if (input.command == DebugCommand::Accept) {
                    result = input;
                } else if (input.command != DebugCommand::Pin && input.command != DebugCommand::Erase) {
                    m_is_editing = false;
                }

                continue;
            }

            switch (input.command) {
                case DebugCommand::Previous:
                case DebugCommand::Next:
                    move(input.command == DebugCommand::Next);
                    break;
                case DebugCommand::Decrease:
                case DebugCommand::Increase:
                case DebugCommand::Accept:
                case DebugCommand::Back:
                case DebugCommand::Pin:
                    result = input;
                    break;
                default:
                    break;
            }
        }

        std::move(m_inputs.begin() + count, m_inputs.end(), m_inputs.begin());
        for (usize i = 0; i < count; ++i) {
            m_inputs.pop_back();
        }

        return result;
    }

    void DebugMenu::move(bool is_next) noexcept {
        const bool is_at_end = is_next ? m_selected + 1 >= m_control_count : m_selected == 0;
        if (!is_at_end) {
            m_selected     = is_next ? m_selected + 1 : m_selected - 1;
            m_is_following = true;
        } else if (is_next) {
            ++m_first_line; // Text after the last control. The next update limits it.
        } else if (m_first_line) {
            --m_first_line;
        }
    }

    template<typename Function>
    void DebugMenu::for_each_entry(Function&& function) const noexcept {
        Name previous;
        for (const Panel& panel : m_panels) {
            const StringView name  = panel.name;
            const StringView rest  = get_rest(name, m_path);
            const usize      slash = rest.find('/');
            if (rest.empty()) {
                continue;
            }

            if (slash == StringView::npos) {
                function(name, false);
                continue;
            }

            // The panels of a submenu follow each other.
            const StringView submenu = name.substr(0, name.size() - rest.size() + slash);
            if (previous != submenu) {
                previous.assign(submenu);
                function(submenu, true);
            }
        }
    }

    void DebugMenu::go_back() noexcept {
        if (m_path.empty()) {
            set_state(State::Closed);
            return;
        }

        const Name path = m_path;
        open(get_parent(path));
        u32 index = 0;
        for_each_entry([&](StringView entry, bool) {
            m_selected = entry == path.view() ? index : m_selected;
            ++index;
        });
    }

    void DebugMenu::open(StringView path) noexcept {
        const Name copy(path); // The path can be part of the current one.
        m_path         = copy;
        m_selected     = 0;
        m_first_line   = 0;
        m_is_following = true;
        m_is_editing   = false;
    }

    // Drawing

    void DebugMenu::update(f32 real_delta_time) noexcept {
        m_quads.clear();
        const bool was_cut = m_is_cut;
        m_is_cut           = false;
        Input input;
        if (m_state == State::Control) {
            repeat_held(real_delta_time);
            input = take_input();
            if (input.command == DebugCommand::Back) {
                go_back();
                input = {};
            }
        }

        m_is_updating = true;
        draw_pinned();
        if (m_state != State::Closed) {
            draw_menu(input);
            if (was_cut) {
                const u32 y = (MARGIN + style::LETTER_HEIGHT) * m_scale;
                draw_text(MARGIN * m_scale, y, "Too much text, the rest is missing", style::WARNING, style::COLUMNS);
            }
        }

        m_is_updating = false;
    }

    void DebugMenu::draw_menu(const Input& input) noexcept {
        Panel* panel = find_panel(m_path);
        if (!panel && !m_path.empty() && std::ranges::none_of(m_panels, [&](const Panel& candidate) {
                return !get_rest(candidate.name, m_path).empty();
            })) {
            open({}); // Its owner has removed the panel.
        }

        if (panel && input.command == DebugCommand::Pin) {
            panel->is_pinned = !panel->is_pinned;
        }

        const u32 line_height = style::LETTER_HEIGHT * m_scale;
        const u32 x           = MARGIN * m_scale;
        const u32 y           = MARGIN * m_scale;
        const u32 lines       = m_height / line_height;
        const u32 line_count  = lines > 4 ? lines - 3 : 1; // Title, hint and margins.
        fill_line(x, y, style::TITLE_BACKGROUND);
        char             buffer[DebugPanel::MAX_TEXT_SIZE];
        const StringView title = format_to(
            buffer,
            "{}{}",
            m_path.empty() ? StringView("Debug menu") : m_path.view(),
            panel && panel->is_pinned ? " (pinned)" : ""
        );
        draw_text(x + style::LETTER_WIDTH * m_scale, y, title, style::CONTROL, style::COLUMNS - 2);

        const bool has_control = m_state == State::Control;
        DebugPanel page(
            *this,
            {
                .x              = x,
                .y              = y + line_height,
                .first_line     = m_first_line,
                .line_count     = line_count,
                .selected       = m_selected,
                .is_highlighted = has_control,
            },
            {.command = input.command, .is_fast = input.is_fast}
        );
        const Name path = m_path;
        if (panel) {
            panel->draw(panel->owner, page);
        } else {
            draw_list(page);
        }

        const u32 shown = std::min(
            page.m_line_count > page.m_view.first_line ? page.m_line_count - page.m_view.first_line : 0,
            line_count
        );
        const u32 hint_y = y + (shown + 1) * line_height;
        fill_line(x, hint_y, style::BACKGROUND);
        draw_text(
            x + style::LETTER_WIDTH * m_scale,
            hint_y,
            has_control ? "Arrows Enter | Esc back | Tab play | P pin | F1 close" : "F1 returns to the menu",
            style::HINT,
            style::COLUMNS - 2
        );

        if (m_path == path) {
            update_scroll(page, line_count);
        } else {
            m_control_count = 0; // Known after the next update.
        }
    }

    void DebugMenu::draw_list(DebugPanel& panel) noexcept {
        Name target;
        for_each_entry([&](StringView path, bool is_submenu) {
            char             buffer[DebugPanel::MAX_TEXT_SIZE];
            const StringView label = get_rest(path, m_path);
            if (panel.button(format_to(buffer, "{}{}", label, is_submenu ? " >" : ""))) {
                target.assign(path);
            }
        });
        if (!panel.m_line_count) {
            panel.text("No panels");
        }

        if (!target.empty()) {
            open(target);
        }
    }

    void DebugMenu::draw_pinned() noexcept {
        const u32 width       = (style::COLUMNS * style::LETTER_WIDTH + MARGIN) * m_scale;
        const u32 line_height = style::LETTER_HEIGHT * m_scale;
        const u32 x           = m_width > width ? m_width - width : 0;
        u32       y           = MARGIN * m_scale;
        for (const Panel& panel : m_panels) {
            if (!panel.is_pinned || (is_open() && panel.name == m_path)) {
                continue;
            }

            if (y + 2 * line_height > m_height) {
                return;
            }

            fill_line(x, y, style::TITLE_BACKGROUND);
            draw_text(x + style::LETTER_WIDTH * m_scale, y, panel.name, style::CONTROL, style::COLUMNS - 2);
            y += line_height;
            const u32  line_count = (m_height - y) / line_height;
            DebugPanel page(*this, {.x = x, .y = y, .line_count = line_count}, {});
            panel.draw(panel.owner, page);
            y += std::min(page.m_line_count, line_count) * line_height + MARGIN * m_scale;
        }
    }

    void DebugMenu::update_scroll(const DebugPanel& panel, u32 line_count) noexcept {
        m_control_count = panel.m_control_count;
        if (m_selected && m_selected >= m_control_count) {
            m_selected = m_control_count ? m_control_count - 1 : 0;
        }

        if (m_is_following && panel.m_selected_line != DebugPanel::NONE) {
            const u32 line = panel.m_selected_line;
            if (line < m_first_line) {
                m_first_line = line;
            } else if (line >= m_first_line + line_count) {
                m_first_line = line - line_count + 1;
            }

            if (!m_selected && line < line_count) {
                m_first_line = 0; // Show the headings above the first control.
            }

            m_is_following = false;
        }

        const u32 last_start = panel.m_line_count > line_count ? panel.m_line_count - line_count : 0;
        m_first_line         = std::min(m_first_line, last_start);
    }

    void DebugMenu::fill_line(u32 x, u32 y, u32 color) noexcept {
        const u32 width = style::COLUMNS * style::LETTER_WIDTH * m_scale;
        add_quad({.position = pack(x, y), .size = pack(width, style::LETTER_HEIGHT * m_scale), .color = color});
    }

    void DebugMenu::draw_text(u32 x, u32 y, StringView text, u32 color, u32 max_columns) noexcept {
        const u32 size   = pack(style::LETTER_WIDTH * m_scale, style::LETTER_HEIGHT * m_scale);
        u32       column = 0;
        for (const char c : text) {
            const u8 code = static_cast<u8>(c);
            if ((code & 0xC0) == 0x80) {
                continue; // Later bytes of a character that is not ASCII.
            }

            if (column == max_columns) {
                return;
            }

            if (c != ' ') {
                const bool is_known = c >= FIRST_LETTER && c <= LAST_LETTER;
                add_quad({
                    .position = pack(x + column * style::LETTER_WIDTH * m_scale, y),
                    .size     = size,
                    .color    = color,
                    .glyph    = is_known ? code : u32{'?'},
                });
            }

            ++column;
        }
    }

    void DebugMenu::add_quad(const DebugQuad& quad) noexcept {
        if (m_quads.size() < m_max_quads) {
            m_quads.push_back(quad);
        } else {
            m_is_cut = true;
        }
    }

    // Changed values

    void DebugMenu::remember_change(TweakableBase& tweakable) noexcept {
        if (std::ranges::find(m_changed, &tweakable) == m_changed.end() && m_changed.size() < MAX_CHANGED) {
            m_changed.push_back(&tweakable);
        }
    }

    StringView DebugMenu::format_changed_tweakables(Span<char> destination) const noexcept {
        usize      size   = 0;
        const auto append = [&](StringView text) {
            const usize count = std::min(text.size(), destination.size() - size);
            std::copy_n(text.data(), count, destination.data() + size);
            size += count;
        };
        const auto append_value = [&](const TweakableBase& tweakable, const TweakableValue& value) {
            char buffer[48];
            switch (tweakable.m_kind) {
                case TweakableKind::Bool:
                    append(value.integer ? "true" : "false");
                    break;
                case TweakableKind::Enum:
                    append(tweakable.m_get_name(static_cast<u32>(value.integer)));
                    break;
                case TweakableKind::Signed:
                case TweakableKind::Unsigned:
                    append(format_to(buffer, "{}", value.integer));
                    break;
                case TweakableKind::Float:
                case TweakableKind::Color:
                    for (u32 i = 0; i < tweakable.m_component_count; ++i) {
                        append(i ? ", " : "");
                        append(format_to(buffer, "{}", value.numbers[i]));
                    }
                    break;
            }
        };
        for (const TweakableBase* const tweakable : m_changed) {
            if (tweakable->is_changed()) {
                append("# ");
                append(tweakable->m_name);
                append(" = ");
                append_value(*tweakable, tweakable->m_value);
                append(", was ");
                append_value(*tweakable, tweakable->m_default);
                append("\n");
            }
        }

        return {destination.data(), size};
    }

} // namespace wmoge::debug_ui

#endif
