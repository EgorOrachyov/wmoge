// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "glfw/glfw_internal.hpp"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace wmoge::platform {

    NativeWindow get_native_window(GLFWwindow* window) noexcept {
        return {
            .kind    = NativeWindowKind::Win32,
            .display = GetModuleHandleW(nullptr),
            .window  = reinterpret_cast<uptr>(glfwGetWin32Window(window)),
        };
    }

} // namespace wmoge::platform
