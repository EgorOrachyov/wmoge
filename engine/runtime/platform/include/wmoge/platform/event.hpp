// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/window.hpp>

#include <type_traits>

namespace wmoge::platform {

    enum class EventType : u8 {
        WindowCloseRequested,
        WindowResized,            ///< Event::size in desktop units.
        WindowFramebufferResized, ///< Event::size in pixels.
        WindowScaleChanged,       ///< Event::scale.
        WindowFocusGained,
        WindowFocusLost, ///< Releases of held keys and mouse buttons follow.
        WindowMinimized,
        WindowMaximized,
        WindowRestored,
        MonitorsChanged,
        KeyPressed,          ///< Event::key.
        KeyRepeated,         ///< Event::key.
        KeyReleased,         ///< Event::key.
        TextEntered,         ///< Event::text.
        MouseMoved,          ///< Event::motion.
        MouseRawMoved,       ///< Event::motion, without acceleration.
        MouseButtonPressed,  ///< Event::mouse_button.
        MouseButtonReleased, ///< Event::mouse_button.
        MouseWheel,          ///< Event::wheel.
        MouseEntered,
        MouseLeft,
        GamepadConnected,     ///< Event::gamepad. All controls start at rest.
        GamepadDisconnected,  ///< Event::gamepad.
        GamepadButtonChanged, ///< Event::gamepad_button.
        GamepadAxisChanged,   ///< Event::gamepad_axis.
        FileDropped,          ///< Event::path.
        EventsLost,           ///< Always last. Reset all device state. Connected gamepads report again.
    };

    /** @brief Physical key position, named after the US layout. */
    enum class Key : u8 {
        Unknown,
        A,
        B,
        C,
        D,
        E,
        F,
        G,
        H,
        I,
        J,
        K,
        L,
        M,
        N,
        O,
        P,
        Q,
        R,
        S,
        T,
        U,
        V,
        W,
        X,
        Y,
        Z,
        Digit0,
        Digit1,
        Digit2,
        Digit3,
        Digit4,
        Digit5,
        Digit6,
        Digit7,
        Digit8,
        Digit9,
        Space,
        Apostrophe,
        Comma,
        Minus,
        Period,
        Slash,
        Semicolon,
        Equal,
        LeftBracket,
        Backslash,
        RightBracket,
        GraveAccent,
        World1, ///< First key absent from US keyboards.
        World2, ///< Second key absent from US keyboards.
        Escape,
        Enter,
        Tab,
        Backspace,
        Insert,
        Delete,
        Right,
        Left,
        Down,
        Up,
        PageUp,
        PageDown,
        Home,
        End,
        CapsLock,
        ScrollLock,
        NumLock,
        PrintScreen,
        Pause,
        F1,
        F2,
        F3,
        F4,
        F5,
        F6,
        F7,
        F8,
        F9,
        F10,
        F11,
        F12,
        F13,
        F14,
        F15,
        F16,
        F17,
        F18,
        F19,
        F20,
        F21,
        F22,
        F23,
        F24,
        Keypad0,
        Keypad1,
        Keypad2,
        Keypad3,
        Keypad4,
        Keypad5,
        Keypad6,
        Keypad7,
        Keypad8,
        Keypad9,
        KeypadDecimal,
        KeypadDivide,
        KeypadMultiply,
        KeypadSubtract,
        KeypadAdd,
        KeypadEnter,
        KeypadEqual,
        LeftShift,
        LeftControl,
        LeftAlt,
        LeftSuper,
        RightShift,
        RightControl,
        RightAlt,
        RightSuper,
        Menu,
        Count,
    };

    enum class KeyModifier : u8 {
        Shift   = 1 << 0,
        Control = 1 << 1,
        Alt     = 1 << 2,
        Super   = 1 << 3,
    };

    enum class MouseButton : u8 {
        Left,
        Right,
        Middle,
        Extra1,
        Extra2,
        Extra3,
        Extra4,
        Extra5,
        Count,
    };

    /** @brief Buttons by position, named after the Xbox layout. */
    enum class GamepadButton : u8 {
        A,
        B,
        X,
        Y,
        LeftShoulder,
        RightShoulder,
        Back,
        Start,
        Guide,
        LeftStick,
        RightStick,
        DpadUp,
        DpadRight,
        DpadDown,
        DpadLeft,
        Count,
    };

    /** @brief Sticks range from -1 to 1, right and down positive. Triggers range from 0 at rest to 1. */
    enum class GamepadAxis : u8 {
        LeftX,
        LeftY,
        RightX,
        RightY,
        LeftTrigger,
        RightTrigger,
        Count,
    };

    /** @brief Decides which icons stand for the buttons. */
    enum class GamepadBrand : u8 {
        Generic,
        Xbox,
        PlayStation,
        Nintendo,
    };

    /** @brief Description of a gamepad. The name is valid until the next pump or wait. */
    struct GamepadInfo {
        StringView   name;
        GamepadBrand brand = GamepadBrand::Generic;
    };

    struct KeyEvent {
        Key                key = Key::Unknown;
        Flags<KeyModifier> modifiers; ///< Held modifiers.
    };

    /** @brief Movement in desktop units, or device units for raw motion. */
    struct MouseMotionEvent {
        f32 x       = 0.0f; ///< Position relative to the window. Zero for raw motion.
        f32 y       = 0.0f; ///< Position relative to the window, down positive. Zero for raw motion.
        f32 delta_x = 0.0f;
        f32 delta_y = 0.0f;
    };

    struct MouseButtonEvent {
        MouseButton        button = MouseButton::Left;
        Flags<KeyModifier> modifiers; ///< Held modifiers.
    };

    /** @brief Scroll offset in notches. Smooth devices report fractions. */
    struct MouseWheelEvent {
        f32 x = 0.0f; ///< Left positive.
        f32 y = 0.0f; ///< Up positive.
    };

    struct GamepadButtonEvent {
        u32           gamepad    = 0; ///< Slot index.
        GamepadButton button     = GamepadButton::A;
        bool          is_pressed = false;
    };

    struct GamepadAxisEvent {
        u32         gamepad = 0; ///< Slot index.
        GamepadAxis axis    = GamepadAxis::LeftX;
        f32         value   = 0.0f; ///< Unfiltered.
    };

    /** @brief One input or window change. Read only the payload named by its type. */
    struct Event {
        EventType    type = EventType::WindowCloseRequested;
        WindowHandle window; ///< Null for monitor, gamepad and lost events.
        TimePoint    time;   ///< Receipt time.

        union {
            WindowSize         size{};
            f32                scale;
            KeyEvent           key;
            char32_t           text; ///< Unicode code point.
            MouseMotionEvent   motion;
            MouseButtonEvent   mouse_button;
            MouseWheelEvent    wheel;
            u32                gamepad; ///< Slot index.
            GamepadButtonEvent gamepad_button;
            GamepadAxisEvent   gamepad_axis;
            StringView         path; ///< UTF-8 with forward slashes, valid as long as the event span.
        };
    };

    static_assert(std::is_trivially_copyable_v<Event>);

    /** @brief Static diagnostic names. */
    [[nodiscard]] WG_ENGINE_API StringView to_string(EventType type) noexcept;
    [[nodiscard]] WG_ENGINE_API StringView to_string(Key key) noexcept;
    [[nodiscard]] WG_ENGINE_API StringView to_string(MouseButton button) noexcept;
    [[nodiscard]] WG_ENGINE_API StringView to_string(GamepadButton button) noexcept;
    [[nodiscard]] WG_ENGINE_API StringView to_string(GamepadAxis axis) noexcept;

} // namespace wmoge::platform
