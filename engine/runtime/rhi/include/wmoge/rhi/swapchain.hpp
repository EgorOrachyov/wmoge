// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/handle.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/resources.hpp>

namespace wmoge::rhi {

    struct Swapchain;
    using SwapchainHandle = Handle<Swapchain>;

    enum class SurfaceKind : u8 {
        Win32,
        X11,
        Wayland,
        Cocoa,
    };

    /** @brief Native window. The application copies the values from the platform. */
    struct SurfaceDesc {
        SurfaceKind kind    = SurfaceKind::Win32;
        void*       display = nullptr; ///< HINSTANCE, Display* or wl_display*. Null for Cocoa.
        u64         window  = 0;       ///< HWND, Window, wl_surface* or NSWindow*.
    };

    enum class PresentMode : u8 {
        VSync,      ///< Wait for the display and never drop a finished frame.
        LowLatency, ///< Show the newest finished frame at each refresh.
        Immediate,  ///< Show frames at once, possibly with tearing.
    };

    /** @brief Destroy the swapchain before its window. */
    struct SwapchainDesc {
        DebugName   name;
        SurfaceDesc surface;
        u32         width        = 0; ///< Pixels.
        u32         height       = 0;
        PresentMode present_mode = PresentMode::VSync; ///< Unsupported modes fall back to VSync.
    };

    /** @brief Actual properties, which can differ from the request. */
    struct SwapchainInfo {
        Format      format       = Format::Undefined; ///< An sRGB format for render targets.
        u32         width        = 0;
        u32         height       = 0;
        PresentMode present_mode = PresentMode::VSync;
    };

    enum class SwapchainState : u8 {
        Ready,
        Suboptimal, ///< Usable, but resizing would match the window better.
        Outdated,   ///< No image. Resize the swapchain and skip its window for one frame.
    };

    /** @brief Image for one frame. It starts in the Undefined state and must reach Present before presentation. */
    struct SwapchainImage {
        SwapchainState state = SwapchainState::Outdated;
        TextureHandle  texture; ///< Owned by the swapchain. Null if outdated.
    };

} // namespace wmoge::rhi
