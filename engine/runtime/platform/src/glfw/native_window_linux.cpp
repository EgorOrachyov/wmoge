// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "glfw/glfw_internal.hpp"

#define GLFW_EXPOSE_NATIVE_X11
#define GLFW_EXPOSE_NATIVE_WAYLAND
#include <GLFW/glfw3native.h>

namespace wmoge::platform {

    NativeWindow get_native_window(GLFWwindow* window) noexcept {
        if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
            return {
                .kind    = NativeWindowKind::Wayland,
                .display = glfwGetWaylandDisplay(),
                .window  = reinterpret_cast<uptr>(glfwGetWaylandWindow(window)),
            };
        }

        return {
            .kind    = NativeWindowKind::X11,
            .display = glfwGetX11Display(),
            .window  = glfwGetX11Window(window),
        };
    }

} // namespace wmoge::platform
