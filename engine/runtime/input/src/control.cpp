// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/line_reader.hpp>
#include <wmoge/input/control.hpp>

#include <algorithm>

namespace wmoge::input {

    namespace {

        using platform::GamepadButton;
        using platform::Key;
        using platform::MouseButton;

        constexpr StringView MODIFIER_NAMES[]     = {"Shift", "Ctrl", "Alt"};
        constexpr StringView MOUSE_BUTTON_NAMES[] = {
            "MouseLeft",
            "MouseRight",
            "MouseMiddle",
            "MouseExtra1",
            "MouseExtra2",
            "MouseExtra3",
            "MouseExtra4",
            "MouseExtra5",
        };
        constexpr StringView TRIGGER_NAMES[] = {"LeftTrigger", "RightTrigger"};
        constexpr StringView STICK_NAMES[]   = {"LeftStick", "RightStick"};
        static_assert(std::size(MODIFIER_NAMES) == static_cast<usize>(ModifierKey::Count));
        static_assert(std::size(MOUSE_BUTTON_NAMES) == static_cast<usize>(MouseButton::Count));

        constexpr Key LEFT_KEYS[]  = {Key::LeftShift, Key::LeftControl, Key::LeftAlt};
        constexpr Key RIGHT_KEYS[] = {Key::RightShift, Key::RightControl, Key::RightAlt};

        /** @brief Number of codes of a type. */
        [[nodiscard]] constexpr usize get_code_count(ControlType type) noexcept {
            switch (type) {
                case ControlType::Key:
                    return static_cast<usize>(Key::Count);
                case ControlType::ModifierKey:
                    return std::size(MODIFIER_NAMES);
                case ControlType::MouseButton:
                    return std::size(MOUSE_BUTTON_NAMES);
                case ControlType::GamepadButton:
                    return static_cast<usize>(GamepadButton::Count);
                case ControlType::GamepadTrigger:
                    return std::size(TRIGGER_NAMES);
                case ControlType::GamepadStick:
                    return std::size(STICK_NAMES);
                default:
                    return 1;
            }
        }

        /** @brief Whether every control of the first list has a partner in the other one. */
        [[nodiscard]] bool have_partners(const Binding& first, const Binding& second) noexcept {
            return std::ranges::all_of(first.held, [&](Control control) {
                return std::ranges::any_of(second.held, [&](Control other) { return control.overlaps(other); });
            });
        }

    } // namespace

    bool Control::overlaps(Control other) const noexcept {
        if (*this == other) {
            return true;
        }

        const auto is_side_of = [](Control control, Control modifier) {
            return modifier.type == ControlType::ModifierKey && control.type == ControlType::Key
                   && (control.code == static_cast<u8>(LEFT_KEYS[modifier.code])
                       || control.code == static_cast<u8>(RIGHT_KEYS[modifier.code]));
        };
        return is_side_of(*this, other) || is_side_of(other, *this);
    }

    bool Binding::overlaps(const Binding& other) const noexcept {
        return control.overlaps(other.control) && have_partners(*this, other) && have_partners(other, *this);
    }

    StringView get_control_name(Control control) noexcept {
        if (control.code >= get_code_count(control.type)) {
            return {};
        }

        switch (control.type) {
            case ControlType::Key:
                return control.code ? platform::to_string(static_cast<Key>(control.code)) : StringView();
            case ControlType::ModifierKey:
                return MODIFIER_NAMES[control.code];
            case ControlType::MouseButton:
                return MOUSE_BUTTON_NAMES[control.code];
            case ControlType::MouseMotion:
                return "MouseMotion";
            case ControlType::MouseWheel:
                return "MouseWheel";
            case ControlType::GamepadButton:
                switch (static_cast<GamepadButton>(control.code)) {
                    case GamepadButton::LeftStick:
                        return "LeftStickPress";
                    case GamepadButton::RightStick:
                        return "RightStickPress";
                    default:
                        return platform::to_string(static_cast<GamepadButton>(control.code));
                }
            case ControlType::GamepadTrigger:
                return TRIGGER_NAMES[control.code];
            case ControlType::GamepadStick:
                return STICK_NAMES[control.code];
            default:
                return {};
        }
    }

    Optional<Control> find_control(StringView name, DeviceKind device) noexcept {
        for (u8 type = 1; type <= static_cast<u8>(ControlType::GamepadStick); ++type) {
            Control control{static_cast<ControlType>(type), 0};
            if (control.get_device() != device) {
                continue;
            }

            for (usize code = 0; code < get_code_count(control.type); ++code) {
                control.code = static_cast<u8>(code);
                if (!name.empty() && get_control_name(control) == name) {
                    return control;
                }
            }
        }

        return {};
    }

    Optional<Binding> parse_binding(StringView text, DeviceKind device) noexcept {
        Binding binding;
        for (usize held_count = 0;; ++held_count) {
            const usize             separator = text.find('+');
            const Optional<Control> control   = find_control(config::trim(text.substr(0, separator)), device);
            if (!control) {
                return {};
            }

            if (separator == StringView::npos) {
                binding.control = *control;
                return binding;
            }

            if (held_count == Binding::MAX_HELD || !control->is_digital()) {
                return {};
            }

            binding.held[held_count] = *control;
            text.remove_prefix(separator + 1);
        }
    }

    FixedString<Binding::MAX_TEXT_SIZE> to_text(const Binding& binding) noexcept {
        FixedString<Binding::MAX_TEXT_SIZE> text;
        for (const Control held : binding.held) {
            if (held.type != ControlType::None) {
                text.append(get_control_name(held));
                text.push_back('+');
            }
        }

        text.append(get_control_name(binding.control));
        return text;
    }

} // namespace wmoge::input
