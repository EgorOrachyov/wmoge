// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/platform/event.hpp>
#include <wmoge/platform/window.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace wmoge::platform {

    /** @brief Return Key::Unknown for keys without a physical name. */
    Key from_glfw_key(int key) noexcept;
    int to_glfw_key(Key key) noexcept;
    Flags<KeyModifier> from_glfw_modifiers(int modifiers) noexcept;

    /** @brief Implemented per OS because native headers define conflicting macros. */
    NativeWindow get_native_window(GLFWwindow* window) noexcept;

} // namespace wmoge::platform
