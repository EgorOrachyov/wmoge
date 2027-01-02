// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/handle.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    struct Window;
    using WindowHandle = Handle<Window>;

    enum class WindowMode : u8 {
        Windowed,
        BorderlessFullscreen,
    };

    enum class CursorMode : u8 {
        Normal,
        Hidden,   ///< Invisible over the window.
        Captured, ///< Invisible and locked to the window. Enables raw motion where supported.
    };

    enum class CursorShape : u8 {
        Arrow,
        Text,
        Crosshair,
        Hand,
        ResizeHorizontal,
        ResizeVertical,
        ResizeDiagonalDown, ///< Top left to bottom right.
        ResizeDiagonalUp,   ///< Bottom left to top right.
        Move,
        NotAllowed,
        Count,
    };

    /** @brief Extent in desktop units for windows and in pixels for framebuffers. Never derive one from the other. */
    struct WindowSize {
        u32 width  = 0;
        u32 height = 0;

        constexpr bool operator==(const WindowSize&) const noexcept = default;
    };

    /** @brief Initial window parameters. */
    struct WindowDesc {
        StringView title        = "WMOGE";     ///< Copied. Cut after 255 bytes at a character boundary.
        WindowSize size         = {1280, 720}; ///< Desktop units, kept for windowed mode while fullscreen.
        WindowMode mode         = WindowMode::Windowed;
        u32        monitor      = 0;    ///< Index into get_monitors() for fullscreen. Missing monitors become primary.
        bool       is_visible   = true; ///< Fullscreen windows are always visible.
        bool       is_resizable = true; ///< User resizing.
    };

    /** @brief Snapshot of one window. */
    struct WindowState {
        WindowSize size;                 ///< Desktop units.
        WindowSize framebuffer_size;     ///< Pixels. Zero while minimized on some platforms.
        f32        content_scale = 1.0f; ///< Suggested interface scale.
        WindowMode mode          = WindowMode::Windowed;
        bool       is_focused    = false;
        bool       is_visible    = false;
        bool       is_minimized  = false;
        bool       is_maximized  = false;
    };

    /** @brief Connected monitor. The name is valid until the next pump or wait. */
    struct Monitor {
        StringView name;
        i32        x = 0;                ///< Left edge in desktop units.
        i32        y = 0;                ///< Top edge in desktop units.
        WindowSize size;                 ///< Desktop units.
        u32        refresh_rate  = 0;    ///< Hertz.
        f32        content_scale = 1.0f; ///< Suggested interface scale.
    };

    enum class NativeWindowKind : u8 {
        Win32,
        X11,
        Wayland,
        Cocoa,
    };

    /** @brief Identifiers for creating a graphics surface. Destroy the surface before the window. */
    struct NativeWindow {
        NativeWindowKind kind    = NativeWindowKind::Win32;
        void*            display = nullptr; ///< HINSTANCE, Display* or wl_display*. Null for Cocoa.
        u64              window  = 0;       ///< HWND, Window, wl_surface* or NSWindow*.
    };

} // namespace wmoge::platform
