// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "event_queue_internal.hpp"
#include "glfw/glfw_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/containers/fixed_pool.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/platform/window_system.hpp>

#include <array>

namespace wmoge::platform {

    /** @brief The only implementation. GLFW state is global, so one initialized instance can exist per process. */
    class GlfwWindowSystem final : public WindowSystem {
    public:
        explicit GlfwWindowSystem(MemoryDomainId memory_domain) noexcept
            : m_allocator(memory_domain),
              m_queue(m_allocator) {}
        ~GlfwWindowSystem() override { shutdown(); }

        Status initialize(const WindowSystemDesc& desc) noexcept;
        void shutdown() noexcept;

        Result<WindowHandle> create_window(const WindowDesc& desc) noexcept override;
        void destroy_window(WindowHandle window) noexcept override;
        WindowState get_window_state(WindowHandle window) const noexcept override;
        NativeWindow get_native_window(WindowHandle window) const noexcept override;
        void set_title(WindowHandle window, StringView title) noexcept override;
        void set_size(WindowHandle window, WindowSize size) noexcept override;
        void set_mode(WindowHandle window, WindowMode mode, u32 monitor) noexcept override;
        void set_visible(WindowHandle window, bool is_visible) noexcept override;
        void set_cursor_mode(WindowHandle window, CursorMode mode) noexcept override;
        void set_cursor_shape(WindowHandle window, CursorShape shape) noexcept override;
        Span<const Monitor> get_monitors() noexcept override;
        Result<StringView> get_key_name(Key key, Span<char> buffer) const noexcept override;
        Result<GamepadInfo> get_gamepad_info(u32 slot) const noexcept override;
        Span<const Event> pump_events() noexcept override;
        Span<const Event> wait_events(Duration timeout) noexcept override;
        void wake_events() noexcept override;

    private:
        static constexpr usize MAX_MONITORS = 16;

        /** @brief Receives native callbacks through its stable address. */
        struct WindowRecord {
            GlfwWindowSystem* system = nullptr;
            GLFWwindow*       native = nullptr;
            WindowHandle      handle;
            int               windowed_x = 0; ///< Placement restored after fullscreen.
            int               windowed_y = 0;
            WindowSize        windowed_size;
            f64               cursor_x     = 0.0;
            f64               cursor_y     = 0.0;
            bool              has_cursor   = false; ///< Whether the last position is a base for relative motion.
            bool              is_raw_input = false;
        };

        struct Gamepad {
            bool                                                       is_connected = false;
            std::array<bool, static_cast<usize>(GamepadButton::Count)> buttons{};
            std::array<f32, static_cast<usize>(GamepadAxis::Count)>    axes{};
        };

        void verify_main_thread() const noexcept;
        GLFWwindow* get_native(WindowHandle window) const noexcept;
        GLFWmonitor* find_monitor(u32 index) const noexcept;
        void enter_fullscreen(WindowRecord& record, GLFWmonitor* monitor) noexcept;
        void push(WindowHandle window, EventType type) noexcept;
        void poll_gamepads() noexcept;
        Span<const Event> finish_pump() noexcept;

        static WindowRecord& get_record(GLFWwindow* window) noexcept;
        static void install_callbacks(GLFWwindow* window) noexcept;
        static void on_monitor(GLFWmonitor* monitor, int event) noexcept;
        static void on_mouse_move(GLFWwindow* window, f64 x, f64 y) noexcept;

    private:
        SystemAllocator                                                 m_allocator;
        EventQueue                                                      m_queue;
        FixedPool<WindowRecord, MAX_WINDOWS, Window>                    m_windows;
        FixedArray<Monitor, MAX_MONITORS>                               m_monitors;
        std::array<GLFWcursor*, static_cast<usize>(CursorShape::Count)> m_cursors{};
        std::array<Gamepad, GLFW_JOYSTICK_LAST + 1>                     m_gamepads{};
        u64                                                             m_main_thread = 0; ///< Zero unless initialized.
        bool                                                            m_has_gamepads = false;
    };

} // namespace wmoge::platform
