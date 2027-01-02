// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/debug_panel.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/memory/allocator.hpp>
    #include <wmoge/debug_ui/debug_menu.hpp>

    #include <algorithm>
    #include <charconv>
    #include <cmath>

    #include "style_internal.hpp"

namespace wmoge::debug_ui {

    namespace {

        constexpr StringView VECTOR_NAMES[] = {"x", "y", "z", "w"};
        constexpr StringView COLOR_NAMES[]  = {"r", "g", "b", "a"};

        /** @brief Read digits with an optional sign and decimal point. Not every library can parse such numbers. */
        [[nodiscard]] bool parse_real(StringView text, f64& out_value) noexcept {
            const bool is_negative = text.starts_with('-');
            f64        value       = 0.0;
            f64        divisor     = 1.0;
            bool       has_point   = false;
            bool       has_digits  = false;
            for (const char c : text.substr(is_negative ? 1 : 0)) {
                if (c == '.' && !has_point) {
                    has_point = true;
                } else if (c >= '0' && c <= '9') {
                    has_digits = true;
                    value      = value * 10.0 + (c - '0');
                    divisor *= has_point ? 10.0 : 1.0;
                } else {
                    return false;
                }
            }

            out_value = (is_negative ? -value : value) / divisor;
            return has_digits;
        }

        template<typename T>
        [[nodiscard]] bool parse_integer(StringView text, T& out_value) noexcept {
            const char* const end    = text.data() + text.size();
            const auto        result = std::from_chars(text.data(), end, out_value);
            return result.ec == std::errc{} && result.ptr == end;
        }

        /** @brief Return a power of ten that divides the range into 100 to 1,000 steps. */
        [[nodiscard]] u64 get_integer_step(u64 range) noexcept {
            u64 step = 1;
            while (range / step >= 1'000) {
                step *= 10;
            }

            return step;
        }

        /** @brief Step to the next multiple of a power of ten, so rounding errors do not add up. */
        [[nodiscard]] f64 step_real(f64 value, f64 range, bool is_up, bool is_fast) noexcept {
            constexpr f64 TOLERANCE = 1.0 + 1e-6; // For limits that a float cannot represent exactly.
            f64           step      = 1.0;
            f64           inverse   = 1.0;
            while (step * 1'000.0 <= range * TOLERANCE) {
                step *= 10.0;
            }

            while (step == 1.0 && 100.0 > range * inverse * TOLERANCE && inverse < 1e12) {
                inverse *= 10.0;
            }

            const f64 count = is_fast ? 10.0 : 1.0;
            return (std::round(value / step * inverse) + (is_up ? count : -count)) * step / inverse;
        }

    } // namespace

    void DebugPanel::heading(StringView text) noexcept {
        draw_line(text, {}, style::HEADING, style::BACKGROUND);
    }

    void DebugPanel::add_line(StringView label, StringView value) noexcept {
        draw_line(label, value, style::TEXT, style::BACKGROUND);
    }

    bool DebugPanel::checkbox(StringView label, bool& value) noexcept {
        const Control control    = begin_control();
        const bool    is_changed = control.command == DebugCommand::Accept || control.command == DebugCommand::Decrease
                                   || control.command == DebugCommand::Increase;
        value                    = value != is_changed;
        add_control(control, label, value ? "[x]" : "[ ]");
        return is_changed;
    }

    bool DebugPanel::button(StringView label) noexcept {
        const Control control = begin_control();
        add_control(control, label, {});
        return control.command == DebugCommand::Accept;
    }

    bool DebugPanel::choose(const Control& control, u32& index, u32 count) noexcept {
        if (!count) {
            return false;
        }

        const u32 previous = index;
        if (control.command == DebugCommand::Increase || control.command == DebugCommand::Accept) {
            index = index + 1 < count ? index + 1 : 0;
        } else if (control.command == DebugCommand::Decrease) {
            index = index > 0 && index < count ? index - 1 : count - 1;
        }

        return index != previous;
    }

    bool
    DebugPanel::edit_number(StringView label, Number& number, const Number& minimum, const Number& maximum) noexcept {
        const Control control    = begin_control();
        const bool    is_editing = control.is_selected && m_menu.m_is_editing;
        const bool    is_step  = control.command == DebugCommand::Increase || control.command == DebugCommand::Decrease;
        const bool    is_up    = control.command == DebugCommand::Increase;
        const bool    is_typed = is_editing && control.command == DebugCommand::Accept;
        const Number  previous = number;
        if (control.command == DebugCommand::Accept) {
            m_menu.m_is_editing = !is_editing;
            if (!is_editing) {
                m_menu.m_edit.clear();
            }
        }

        const StringView typed      = m_menu.m_edit;
        bool             is_changed = false;
        switch (number.kind) {
            case NumberKind::Signed: {
                // Unsigned arithmetic, because the range may exceed the signed type.
                const u64 range = static_cast<u64>(maximum.integer) - static_cast<u64>(minimum.integer);
                const u64 step  = get_integer_step(range) * (control.is_fast ? 10 : 1);
                if (is_step) {
                    number.integer    = std::clamp(number.integer, minimum.integer, maximum.integer);
                    const i64 end     = is_up ? maximum.integer : minimum.integer;
                    const u64 room    = is_up ? static_cast<u64>(end) - static_cast<u64>(number.integer)
                                              : static_cast<u64>(number.integer) - static_cast<u64>(end);
                    const u64 current = static_cast<u64>(number.integer);
                    number.integer    = room <= step ? end : static_cast<i64>(is_up ? current + step : current - step);
                } else if (is_typed && parse_integer(typed, number.integer)) {
                    number.integer = std::clamp(number.integer, minimum.integer, maximum.integer);
                }

                is_changed = number.integer != previous.integer;
                break;
            }
            case NumberKind::Unsigned: {
                const u64 step = get_integer_step(maximum.natural - minimum.natural) * (control.is_fast ? 10 : 1);
                if (is_step) {
                    number.natural = std::clamp(number.natural, minimum.natural, maximum.natural);
                    const u64 end  = is_up ? maximum.natural : minimum.natural;
                    const u64 room = is_up ? end - number.natural : number.natural - end;
                    number.natural = room <= step ? end : is_up ? number.natural + step : number.natural - step;
                } else if (is_typed && parse_integer(typed, number.natural)) {
                    number.natural = std::clamp(number.natural, minimum.natural, maximum.natural);
                }

                is_changed = number.natural != previous.natural;
                break;
            }
            case NumberKind::Float:
            case NumberKind::Double: {
                f64 value = number.real;
                if (is_step) {
                    value = step_real(value, maximum.real - minimum.real, is_up, control.is_fast);
                }

                if (is_step || (is_typed && parse_real(typed, value))) {
                    number.real = std::clamp(value, minimum.real, maximum.real);
                }

                is_changed = number.real != previous.real;
                break;
            }
        }

        char       buffer[48];
        StringView text;
        if (control.is_selected && m_menu.m_is_editing) {
            text = format_to(buffer, "{}_", m_menu.m_edit);
        } else {
            text = format_number(number, buffer);
        }

        add_control(control, label, text);
        return is_changed;
    }

    StringView DebugPanel::format_number(const Number& number, Span<char> buffer) noexcept {
        switch (number.kind) {
            case NumberKind::Signed:
                return format_to(buffer, "{}", number.integer);
            case NumberKind::Unsigned:
                return format_to(buffer, "{}", number.natural);
            case NumberKind::Float:
                return format_to(buffer, "{}", static_cast<f32>(number.real));
            case NumberKind::Double:
                break;
        }

        return format_to(buffer, "{}", number.real);
    }

    bool DebugPanel::tweakable(TweakableBase& tweakable) noexcept {
        TweakableValue& value      = tweakable.m_value;
        bool            is_changed = false;
        switch (tweakable.m_kind) {
            case TweakableKind::Bool: {
                bool is_on    = value.integer != 0;
                is_changed    = checkbox(tweakable.m_name, is_on);
                value.integer = is_on;
                break;
            }
            case TweakableKind::Enum: {
                u32 index  = static_cast<u32>(value.integer);
                is_changed = select(
                    tweakable.m_name,
                    index,
                    static_cast<u32>(tweakable.m_maximum.integer) + 1,
                    tweakable.m_get_name
                );
                value.integer = index;
                break;
            }
            case TweakableKind::Signed:
            case TweakableKind::Unsigned:
                is_changed =
                    slider(tweakable.m_name, value.integer, tweakable.m_minimum.integer, tweakable.m_maximum.integer);
                break;
            case TweakableKind::Float:
            case TweakableKind::Color: {
                const auto& names = tweakable.m_kind == TweakableKind::Color ? COLOR_NAMES : VECTOR_NAMES;
                for (u32 i = 0; i < tweakable.m_component_count; ++i) {
                    char       buffer[MAX_TEXT_SIZE];
                    StringView label = tweakable.m_name;
                    if (tweakable.m_component_count > 1) {
                        label = format_text(buffer, "{}.{}", tweakable.m_name, names[i]);
                    }

                    // All components must run, even after a change.
                    is_changed |=
                        slider(label, value.numbers[i], tweakable.m_minimum.numbers[i], tweakable.m_maximum.numbers[i]);
                }
                break;
            }
        }

        if (is_changed) {
            m_menu.remember_change(tweakable);
        }

        return is_changed;
    }

    DebugPanel::Control DebugPanel::begin_control() noexcept {
        const u32 index = m_control_count++;
        if (index != m_view.selected) {
            return {};
        }

        m_selected_line     = m_line_count;
        Control control     = m_input;
        control.is_selected = true;
        return control;
    }

    void DebugPanel::add_control(const Control& control, StringView label, StringView value) noexcept {
        const u32 selection = m_view.is_highlighted ? style::SELECTED_BACKGROUND : style::WATCHED_BACKGROUND;
        draw_line(label, value, style::CONTROL, control.is_selected ? selection : style::BACKGROUND);
    }

    void DebugPanel::draw_line(StringView label, StringView value, u32 color, u32 background) noexcept {
        const u32 line = m_line_count++;
        if (line < m_view.first_line || line - m_view.first_line >= m_view.line_count) {
            return;
        }

        const u32 scale = m_menu.m_scale;
        const u32 y     = m_view.y + (line - m_view.first_line) * style::LETTER_HEIGHT * scale;
        m_menu.fill_line(m_view.x, y, background);
        const u32 label_size = (value.empty() ? style::COLUMNS : style::VALUE_COLUMN) - 2;
        m_menu.draw_text(m_view.x + style::LETTER_WIDTH * scale, y, label, color, label_size);
        if (!value.empty()) {
            const u32 x = m_view.x + style::VALUE_COLUMN * style::LETTER_WIDTH * scale;
            m_menu.draw_text(x, y, value, style::VALUE, style::COLUMNS - style::VALUE_COLUMN - 1);
        }
    }

} // namespace wmoge::debug_ui

#endif
