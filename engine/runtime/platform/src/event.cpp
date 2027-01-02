// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/event.hpp>

#include <magic_enum.hpp>

namespace wmoge::platform {

    namespace {

        template<typename E>
        StringView get_enum_name(E value) noexcept {
            const auto name = magic_enum::enum_name(value);
            return name.empty() ? StringView{"Unknown"} : name;
        }

    } // namespace

    StringView to_string(EventType type) noexcept {
        return get_enum_name(type);
    }

    StringView to_string(Key key) noexcept {
        static_assert(static_cast<u32>(Key::Count) < MAGIC_ENUM_RANGE_MAX);
        return get_enum_name(key);
    }

    StringView to_string(MouseButton button) noexcept {
        return get_enum_name(button);
    }

    StringView to_string(GamepadButton button) noexcept {
        return get_enum_name(button);
    }

    StringView to_string(GamepadAxis axis) noexcept {
        return get_enum_name(axis);
    }

} // namespace wmoge::platform
