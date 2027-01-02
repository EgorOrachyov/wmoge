// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "glfw/glfw_internal.hpp"

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3native.h>

namespace wmoge::platform {

    NativeWindow get_native_window(GLFWwindow* window) noexcept {
        return {
            .kind    = NativeWindowKind::Cocoa,
            .display = nullptr,
            .window  = reinterpret_cast<uptr>(glfwGetCocoaWindow(window)),
        };
    }

} // namespace wmoge::platform
