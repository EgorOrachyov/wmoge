// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/input/input_files.generated.hpp>
#include <wmoge/platform/event.hpp>

namespace wmoge::input {

    enum class ControlType : u8 {
        None,
        Key,            ///< Code is platform::Key.
        ModifierKey,    ///< Either side of `Shift`, `Ctrl` or `Alt`. Code is ModifierKey.
        MouseButton,    ///< Code is platform::MouseButton.
        MouseMotion,    ///< `MouseMotion`.
        MouseWheel,     ///< `MouseWheel`.
        GamepadButton,  ///< Code is platform::GamepadButton.
        GamepadTrigger, ///< `LeftTrigger` or `RightTrigger`. Pressed halfway, it also counts as a button.
        GamepadStick,   ///< `LeftStick` or `RightStick`.
    };

    enum class ModifierKey : u8 {
        Shift,
        Ctrl,
        Alt,
        Count,
    };

    /** @brief One key, button, stick or movement of a device. */
    struct Control {
        ControlType type = ControlType::None;
        u8          code = 0;

        constexpr bool operator==(const Control&) const noexcept = default;

        [[nodiscard]] static constexpr Control key(platform::Key key) noexcept {
            return {ControlType::Key, static_cast<u8>(key)};
        }
        [[nodiscard]] static constexpr Control modifier(ModifierKey key) noexcept {
            return {ControlType::ModifierKey, static_cast<u8>(key)};
        }
        [[nodiscard]] static constexpr Control mouse_button(platform::MouseButton button) noexcept {
            return {ControlType::MouseButton, static_cast<u8>(button)};
        }
        [[nodiscard]] static constexpr Control gamepad_button(platform::GamepadButton button) noexcept {
            return {ControlType::GamepadButton, static_cast<u8>(button)};
        }

        /** @brief Whether the control has only two states. */
        [[nodiscard]] constexpr bool is_digital() const noexcept {
            return type == ControlType::Key || type == ControlType::ModifierKey || type == ControlType::MouseButton
                   || type == ControlType::GamepadButton || type == ControlType::GamepadTrigger;
        }

        [[nodiscard]] constexpr DeviceKind get_device() const noexcept {
            return type >= ControlType::GamepadButton ? DeviceKind::Gamepad : DeviceKind::KeyboardMouse;
        }

        /** @brief Whether both can mean the same key, such as `Shift` and `LeftShift`. */
        [[nodiscard]] WG_ENGINE_API bool overlaps(Control other) const noexcept;
    };

    /** @brief A control and up to two others that must already be held. */
    struct Binding {
        static constexpr usize MAX_HELD      = 2;
        static constexpr usize MAX_TEXT_SIZE = 63;

        Control control;
        Control held[MAX_HELD];

        constexpr bool operator==(const Binding&) const noexcept = default;

        [[nodiscard]] constexpr bool empty() const noexcept { return control.type == ControlType::None; }

        [[nodiscard]] constexpr u32 get_held_count() const noexcept {
            return (held[0].type != ControlType::None ? 1u : 0u) + (held[1].type != ControlType::None ? 1u : 0u);
        }

        /** @brief Whether both can fire at the same time, regardless of the order of the held controls. */
        [[nodiscard]] WG_ENGINE_API bool overlaps(const Binding& other) const noexcept;
    };

    /** @brief Return the name used in files. It is empty for no control. */
    [[nodiscard]] WG_ENGINE_API StringView get_control_name(Control control) noexcept;

    /** @brief Return the control with a name. Some names mean different controls on both kinds of devices. */
    [[nodiscard]] WG_ENGINE_API Optional<Control> find_control(StringView name, DeviceKind device) noexcept;

    /** @brief Read a text such as `Shift+R`. The last control triggers. */
    [[nodiscard]] WG_ENGINE_API Optional<Binding> parse_binding(StringView text, DeviceKind device) noexcept;

    /** @brief Write the text that `parse_binding` reads. */
    [[nodiscard]] WG_ENGINE_API FixedString<Binding::MAX_TEXT_SIZE> to_text(const Binding& binding) noexcept;

} // namespace wmoge::input
