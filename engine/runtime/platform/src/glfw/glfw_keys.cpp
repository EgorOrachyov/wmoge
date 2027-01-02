// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "glfw/glfw_internal.hpp"

#include <array>

namespace wmoge::platform {

    namespace {

        struct KeyPair {
            Key key;
            int native;
        };

        constexpr KeyPair KEY_PAIRS[] = {
            {Key::A, GLFW_KEY_A},
            {Key::B, GLFW_KEY_B},
            {Key::C, GLFW_KEY_C},
            {Key::D, GLFW_KEY_D},
            {Key::E, GLFW_KEY_E},
            {Key::F, GLFW_KEY_F},
            {Key::G, GLFW_KEY_G},
            {Key::H, GLFW_KEY_H},
            {Key::I, GLFW_KEY_I},
            {Key::J, GLFW_KEY_J},
            {Key::K, GLFW_KEY_K},
            {Key::L, GLFW_KEY_L},
            {Key::M, GLFW_KEY_M},
            {Key::N, GLFW_KEY_N},
            {Key::O, GLFW_KEY_O},
            {Key::P, GLFW_KEY_P},
            {Key::Q, GLFW_KEY_Q},
            {Key::R, GLFW_KEY_R},
            {Key::S, GLFW_KEY_S},
            {Key::T, GLFW_KEY_T},
            {Key::U, GLFW_KEY_U},
            {Key::V, GLFW_KEY_V},
            {Key::W, GLFW_KEY_W},
            {Key::X, GLFW_KEY_X},
            {Key::Y, GLFW_KEY_Y},
            {Key::Z, GLFW_KEY_Z},
            {Key::Digit0, GLFW_KEY_0},
            {Key::Digit1, GLFW_KEY_1},
            {Key::Digit2, GLFW_KEY_2},
            {Key::Digit3, GLFW_KEY_3},
            {Key::Digit4, GLFW_KEY_4},
            {Key::Digit5, GLFW_KEY_5},
            {Key::Digit6, GLFW_KEY_6},
            {Key::Digit7, GLFW_KEY_7},
            {Key::Digit8, GLFW_KEY_8},
            {Key::Digit9, GLFW_KEY_9},
            {Key::Space, GLFW_KEY_SPACE},
            {Key::Apostrophe, GLFW_KEY_APOSTROPHE},
            {Key::Comma, GLFW_KEY_COMMA},
            {Key::Minus, GLFW_KEY_MINUS},
            {Key::Period, GLFW_KEY_PERIOD},
            {Key::Slash, GLFW_KEY_SLASH},
            {Key::Semicolon, GLFW_KEY_SEMICOLON},
            {Key::Equal, GLFW_KEY_EQUAL},
            {Key::LeftBracket, GLFW_KEY_LEFT_BRACKET},
            {Key::Backslash, GLFW_KEY_BACKSLASH},
            {Key::RightBracket, GLFW_KEY_RIGHT_BRACKET},
            {Key::GraveAccent, GLFW_KEY_GRAVE_ACCENT},
            {Key::World1, GLFW_KEY_WORLD_1},
            {Key::World2, GLFW_KEY_WORLD_2},
            {Key::Escape, GLFW_KEY_ESCAPE},
            {Key::Enter, GLFW_KEY_ENTER},
            {Key::Tab, GLFW_KEY_TAB},
            {Key::Backspace, GLFW_KEY_BACKSPACE},
            {Key::Insert, GLFW_KEY_INSERT},
            {Key::Delete, GLFW_KEY_DELETE},
            {Key::Right, GLFW_KEY_RIGHT},
            {Key::Left, GLFW_KEY_LEFT},
            {Key::Down, GLFW_KEY_DOWN},
            {Key::Up, GLFW_KEY_UP},
            {Key::PageUp, GLFW_KEY_PAGE_UP},
            {Key::PageDown, GLFW_KEY_PAGE_DOWN},
            {Key::Home, GLFW_KEY_HOME},
            {Key::End, GLFW_KEY_END},
            {Key::CapsLock, GLFW_KEY_CAPS_LOCK},
            {Key::ScrollLock, GLFW_KEY_SCROLL_LOCK},
            {Key::NumLock, GLFW_KEY_NUM_LOCK},
            {Key::PrintScreen, GLFW_KEY_PRINT_SCREEN},
            {Key::Pause, GLFW_KEY_PAUSE},
            {Key::F1, GLFW_KEY_F1},
            {Key::F2, GLFW_KEY_F2},
            {Key::F3, GLFW_KEY_F3},
            {Key::F4, GLFW_KEY_F4},
            {Key::F5, GLFW_KEY_F5},
            {Key::F6, GLFW_KEY_F6},
            {Key::F7, GLFW_KEY_F7},
            {Key::F8, GLFW_KEY_F8},
            {Key::F9, GLFW_KEY_F9},
            {Key::F10, GLFW_KEY_F10},
            {Key::F11, GLFW_KEY_F11},
            {Key::F12, GLFW_KEY_F12},
            {Key::F13, GLFW_KEY_F13},
            {Key::F14, GLFW_KEY_F14},
            {Key::F15, GLFW_KEY_F15},
            {Key::F16, GLFW_KEY_F16},
            {Key::F17, GLFW_KEY_F17},
            {Key::F18, GLFW_KEY_F18},
            {Key::F19, GLFW_KEY_F19},
            {Key::F20, GLFW_KEY_F20},
            {Key::F21, GLFW_KEY_F21},
            {Key::F22, GLFW_KEY_F22},
            {Key::F23, GLFW_KEY_F23},
            {Key::F24, GLFW_KEY_F24},
            {Key::Keypad0, GLFW_KEY_KP_0},
            {Key::Keypad1, GLFW_KEY_KP_1},
            {Key::Keypad2, GLFW_KEY_KP_2},
            {Key::Keypad3, GLFW_KEY_KP_3},
            {Key::Keypad4, GLFW_KEY_KP_4},
            {Key::Keypad5, GLFW_KEY_KP_5},
            {Key::Keypad6, GLFW_KEY_KP_6},
            {Key::Keypad7, GLFW_KEY_KP_7},
            {Key::Keypad8, GLFW_KEY_KP_8},
            {Key::Keypad9, GLFW_KEY_KP_9},
            {Key::KeypadDecimal, GLFW_KEY_KP_DECIMAL},
            {Key::KeypadDivide, GLFW_KEY_KP_DIVIDE},
            {Key::KeypadMultiply, GLFW_KEY_KP_MULTIPLY},
            {Key::KeypadSubtract, GLFW_KEY_KP_SUBTRACT},
            {Key::KeypadAdd, GLFW_KEY_KP_ADD},
            {Key::KeypadEnter, GLFW_KEY_KP_ENTER},
            {Key::KeypadEqual, GLFW_KEY_KP_EQUAL},
            {Key::LeftShift, GLFW_KEY_LEFT_SHIFT},
            {Key::LeftControl, GLFW_KEY_LEFT_CONTROL},
            {Key::LeftAlt, GLFW_KEY_LEFT_ALT},
            {Key::LeftSuper, GLFW_KEY_LEFT_SUPER},
            {Key::RightShift, GLFW_KEY_RIGHT_SHIFT},
            {Key::RightControl, GLFW_KEY_RIGHT_CONTROL},
            {Key::RightAlt, GLFW_KEY_RIGHT_ALT},
            {Key::RightSuper, GLFW_KEY_RIGHT_SUPER},
            {Key::Menu, GLFW_KEY_MENU},
        };

        static_assert(sizeof(KEY_PAIRS) / sizeof(KEY_PAIRS[0]) == static_cast<usize>(Key::Count) - 1);

        constexpr auto FROM_NATIVE = [] {
            std::array<Key, GLFW_KEY_LAST + 1> table{};
            for (const KeyPair& pair : KEY_PAIRS) {
                table[static_cast<usize>(pair.native)] = pair.key;
            }

            return table;
        }();

        constexpr auto TO_NATIVE = [] {
            std::array<int, static_cast<usize>(Key::Count)> table{GLFW_KEY_UNKNOWN};
            for (const KeyPair& pair : KEY_PAIRS) {
                table[static_cast<usize>(pair.key)] = pair.native;
            }

            return table;
        }();

    } // namespace

    Key from_glfw_key(int key) noexcept {
        return key >= 0 && key <= GLFW_KEY_LAST ? FROM_NATIVE[static_cast<usize>(key)] : Key::Unknown;
    }

    int to_glfw_key(Key key) noexcept {
        return key < Key::Count ? TO_NATIVE[static_cast<usize>(key)] : GLFW_KEY_UNKNOWN;
    }

    Flags<KeyModifier> from_glfw_modifiers(int modifiers) noexcept {
        static_assert(static_cast<int>(KeyModifier::Shift) == GLFW_MOD_SHIFT);
        static_assert(static_cast<int>(KeyModifier::Control) == GLFW_MOD_CONTROL);
        static_assert(static_cast<int>(KeyModifier::Alt) == GLFW_MOD_ALT);
        static_assert(static_cast<int>(KeyModifier::Super) == GLFW_MOD_SUPER);

        constexpr int MASK = GLFW_MOD_SHIFT | GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER;
        return Flags<KeyModifier>::from_bits(static_cast<u8>(modifiers & MASK));
    }

} // namespace wmoge::platform
