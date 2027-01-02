// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/event.hpp>
#include <wmoge/platform/window.hpp>

namespace wmoge::platform {

    /** @brief Startup capacity and accounting. */
    struct WindowSystemDesc {
        MemoryDomainId memory_domain   = 0;         ///< Charged for the event queue and the window backend.
        u32            max_events      = 1024;      ///< Events per pump.
        usize          max_event_bytes = 64 * 1024; ///< Text referenced by the events of one pump.
    };

    /**
     * @brief Windows, monitors, cursors and the ordered event stream.
     *
     * @par Thread safety
     * All operations except wake_events run on the main thread, which is the thread that initialized the service.
     * Violations and stale window handles are fatal in every build.
     */
    class WindowSystem {
    public:
        static constexpr usize MAX_WINDOWS = 16;

        virtual ~WindowSystem() = default;

        /** @brief Return OutOfCapacity at the window limit and SystemError if the OS refuses. */
        [[nodiscard]] virtual Result<WindowHandle> create_window(const WindowDesc& desc) noexcept = 0;

        /** @brief Invalidate the handle and discard its unread events. Destroy its graphics surface first. */
        virtual void destroy_window(WindowHandle window) noexcept = 0;

        [[nodiscard]] virtual WindowState get_window_state(WindowHandle window) const noexcept   = 0;
        [[nodiscard]] virtual NativeWindow get_native_window(WindowHandle window) const noexcept = 0;

        /** @brief Request changes. Results arrive as events. */
        virtual void set_title(WindowHandle window, StringView title) noexcept                = 0;
        virtual void set_size(WindowHandle window, WindowSize size) noexcept                  = 0;
        virtual void set_mode(WindowHandle window, WindowMode mode, u32 monitor = 0) noexcept = 0;
        virtual void set_visible(WindowHandle window, bool is_visible) noexcept               = 0;
        virtual void set_cursor_mode(WindowHandle window, CursorMode mode) noexcept           = 0;
        virtual void set_cursor_shape(WindowHandle window, CursorShape shape) noexcept        = 0;

        /** @brief Connected monitors, primary first. Valid until the next call, pump or wait. */
        [[nodiscard]] virtual Span<const Monitor> get_monitors() noexcept = 0;

        /** @brief Write the terminated key name under the current layout. Keys without text use their Key name. */
        [[nodiscard]] virtual Result<StringView> get_key_name(Key key, Span<char> buffer) const noexcept = 0;

        /** @brief Describe a connected gamepad. Return NotFound for other slots. */
        [[nodiscard]] virtual Result<GamepadInfo> get_gamepad_info(u32 slot) const noexcept = 0;

        /** @brief Return everything received since the last call. Valid until the next pump or wait. */
        [[nodiscard]] virtual Span<const Event> pump_events() noexcept = 0;

        /** @brief As pump_events, but first block until an event, wake_events or the timeout. */
        [[nodiscard]] virtual Span<const Event> wait_events(Duration timeout) noexcept = 0;

        /** @brief End a wait from any thread while the service is initialized. */
        virtual void wake_events() noexcept = 0;
    };

} // namespace wmoge::platform
