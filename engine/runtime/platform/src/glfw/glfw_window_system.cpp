// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "glfw/glfw_window_system_internal.hpp"

#include "gamepad_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/thread.hpp>
#include <wmoge/platform/unicode.hpp>

#include <atomic>
#include <cstring>
#include <new>

namespace wmoge::platform {

    namespace {

        constexpr u32   MAX_WINDOW_EXTENT = 65535;
        constexpr usize MAX_TITLE_SIZE    = 255;

        constinit std::atomic<bool> is_glfw_claimed{false};
        constinit std::atomic<bool> is_error_log_enabled{true};
        constinit GlfwWindowSystem* active_system = nullptr; ///< Main thread only, for callbacks without a window.

        /** @brief Precedes each GLFW block because WMOGE allocators cannot reallocate. */
        struct alignas(Allocator::DEFAULT_ALIGNMENT) BlockHeader {
            usize size;
        };

        /** @brief GLFW dereferences results without checking them, so exhaustion must end here. */
        void* allocate_block(usize size, void* user) {
            // Native event paths such as file drops may allocate during a frame.
            ExecutionContext context      = get_execution_context();
            context.allow_heap_allocation = true;
            const ExecutionScope scope(context);

            void* storage = static_cast<Allocator*>(user)->allocate(sizeof(BlockHeader) + size, WG_ALLOC_META("glfw"));
            return ::new (storage) BlockHeader{size} + 1;
        }

        void free_block(void* block, void* user) {
            if (block != nullptr) {
                static_cast<Allocator*>(user)->deallocate(static_cast<BlockHeader*>(block) - 1);
            }
        }

        void* reallocate_block(void* block, usize size, void* user) {
            void* const resized   = allocate_block(size, user);
            const usize old_size  = (static_cast<BlockHeader*>(block) - 1)->size;
            const usize copy_size = old_size < size ? old_size : size;
            std::memcpy(resized, block, copy_size);
            free_block(block, user);
            return resized;
        }

        void on_error([[maybe_unused]] int code, [[maybe_unused]] const char* description) {
            if (is_error_log_enabled.load()) {
                WG_LOG_ERROR(LOG_PLATFORM, "GLFW error {:#x}: {}", code, StringView{description});
            }
        }

        FixedString<MAX_TITLE_SIZE> make_title(StringView title) noexcept {
            return FixedString<MAX_TITLE_SIZE>{truncate_utf8(title, MAX_TITLE_SIZE)};
        }

        bool is_valid_size(WindowSize size) noexcept {
            return size.width != 0 && size.height != 0 && size.width <= MAX_WINDOW_EXTENT
                   && size.height <= MAX_WINDOW_EXTENT;
        }

        WindowSize to_size(int width, int height) noexcept {
            return {static_cast<u32>(width), static_cast<u32>(height)};
        }

        int to_glfw_cursor(CursorShape shape) noexcept {
            switch (shape) {
                case CursorShape::Text:
                    return GLFW_IBEAM_CURSOR;
                case CursorShape::Crosshair:
                    return GLFW_CROSSHAIR_CURSOR;
                case CursorShape::Hand:
                    return GLFW_POINTING_HAND_CURSOR;
                case CursorShape::ResizeHorizontal:
                    return GLFW_RESIZE_EW_CURSOR;
                case CursorShape::ResizeVertical:
                    return GLFW_RESIZE_NS_CURSOR;
                case CursorShape::ResizeDiagonalDown:
                    return GLFW_RESIZE_NWSE_CURSOR;
                case CursorShape::ResizeDiagonalUp:
                    return GLFW_RESIZE_NESW_CURSOR;
                case CursorShape::Move:
                    return GLFW_RESIZE_ALL_CURSOR;
                case CursorShape::NotAllowed:
                    return GLFW_NOT_ALLOWED_CURSOR;
                default:
                    return GLFW_ARROW_CURSOR;
            }
        }

        /** @brief Wayland keeps window positions private. */
        bool has_window_positions() noexcept {
            return glfwGetPlatform() != GLFW_PLATFORM_WAYLAND;
        }

    } // namespace

    Status GlfwWindowSystem::initialize(const WindowSystemDesc& desc) noexcept {
        WG_VERIFY(m_main_thread == 0, "The window system is already initialized");
        WG_VERIFY(!is_glfw_claimed.exchange(true), "Only one window system can exist per process");

        m_main_thread = get_current_thread_id();
        active_system = this;
        if (const Status status = m_queue.initialize(desc.max_events, desc.max_event_bytes); !status) {
            shutdown();
            return status;
        }

        const GLFWallocator allocator{&allocate_block, &reallocate_block, &free_block, &m_allocator};
        glfwInitAllocator(&allocator);
        glfwSetErrorCallback(&on_error);
        glfwInitHint(GLFW_JOYSTICK_HAT_BUTTONS, GLFW_FALSE);
        glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);
        if (glfwInit() == GLFW_FALSE) {
            shutdown();
            return StatusCode::SystemError;
        }

        glfwSetMonitorCallback([](GLFWmonitor* monitor, int event) { on_monitor(monitor, event); });

        // Some platforms lack shapes, which then fall back to the arrow.
        is_error_log_enabled.store(false);
        for (usize i = 0; i < m_cursors.size(); ++i) {
            m_cursors[i] = glfwCreateStandardCursor(to_glfw_cursor(static_cast<CursorShape>(i)));
        }
        is_error_log_enabled.store(true);

        // The first query starts the device backend, so its allocations and failures stay in initialization.
        glfwGetError(nullptr);
        glfwJoystickPresent(GLFW_JOYSTICK_1);
        m_has_gamepads = glfwGetError(nullptr) == GLFW_NO_ERROR;
        return StatusCode::Ok;
    }

    void GlfwWindowSystem::shutdown() noexcept {
        if (m_main_thread == 0) {
            return;
        }

        verify_main_thread();
        if (!m_windows.empty()) {
            WG_LOG_WARNING(LOG_PLATFORM, "Destroying {} remaining windows", m_windows.size());
            m_windows.for_each([](WindowHandle, WindowRecord& record) { glfwDestroyWindow(record.native); });
            m_windows.clear();
        }

        glfwTerminate();
        glfwSetErrorCallback(nullptr);
        glfwInitAllocator(nullptr);

        m_queue.release();
        m_monitors.clear();
        m_cursors      = {};
        m_gamepads     = {};
        m_has_gamepads = false;
        m_main_thread  = 0;
        active_system  = nullptr;
        is_glfw_claimed.store(false);
    }

    Result<WindowHandle> GlfwWindowSystem::create_window(const WindowDesc& desc) noexcept {
        verify_main_thread();
        if (!is_valid_size(desc.size)) {
            return StatusCode::InvalidArgument;
        }

        if (m_windows.full()) {
            return StatusCode::OutOfCapacity;
        }

        // Show the window only after installing callbacks, so its first focus and size reach the queue.
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
        glfwWindowHint(GLFW_RESIZABLE, desc.is_resizable ? GLFW_TRUE : GLFW_FALSE);
        GLFWwindow* const native = glfwCreateWindow(
            static_cast<int>(desc.size.width),
            static_cast<int>(desc.size.height),
            make_title(desc.title).c_str(),
            nullptr,
            nullptr
        );
        if (native == nullptr) {
            return StatusCode::SystemError;
        }

        const WindowHandle handle = m_windows.emplace();
        WindowRecord&      record = m_windows.get(handle);
        record.system             = this;
        record.native             = native;
        record.handle             = handle;
        glfwSetWindowUserPointer(native, &record);
        install_callbacks(native);

        if (desc.mode == WindowMode::BorderlessFullscreen) {
            set_mode(handle, desc.mode, desc.monitor);
        } else if (desc.is_visible) {
            glfwShowWindow(native);
        }

        return handle;
    }

    void GlfwWindowSystem::destroy_window(WindowHandle window) noexcept {
        glfwDestroyWindow(get_native(window));
        m_windows.destroy(window);
        m_queue.discard(window);
    }

    WindowState GlfwWindowSystem::get_window_state(WindowHandle window) const noexcept {
        GLFWwindow* const native = get_native(window);
        WindowState       state;

        int width  = 0;
        int height = 0;
        glfwGetWindowSize(native, &width, &height);
        state.size = to_size(width, height);
        glfwGetFramebufferSize(native, &width, &height);
        state.framebuffer_size = to_size(width, height);
        glfwGetWindowContentScale(native, &state.content_scale, nullptr);

        const bool is_fullscreen = glfwGetWindowMonitor(native) != nullptr;
        state.mode               = is_fullscreen ? WindowMode::BorderlessFullscreen : WindowMode::Windowed;
        state.is_focused         = glfwGetWindowAttrib(native, GLFW_FOCUSED) != 0;
        state.is_visible         = glfwGetWindowAttrib(native, GLFW_VISIBLE) != 0;
        state.is_minimized       = glfwGetWindowAttrib(native, GLFW_ICONIFIED) != 0;
        state.is_maximized       = glfwGetWindowAttrib(native, GLFW_MAXIMIZED) != 0;
        return state;
    }

    NativeWindow GlfwWindowSystem::get_native_window(WindowHandle window) const noexcept {
        return platform::get_native_window(get_native(window));
    }

    void GlfwWindowSystem::set_title(WindowHandle window, StringView title) noexcept {
        glfwSetWindowTitle(get_native(window), make_title(title).c_str());
    }

    void GlfwWindowSystem::set_size(WindowHandle window, WindowSize size) noexcept {
        GLFWwindow* const native = get_native(window);
        WG_VERIFY(is_valid_size(size));

        // Resizing a fullscreen window in GLFW would change the video mode.
        if (glfwGetWindowMonitor(native) != nullptr) {
            m_windows.get(window).windowed_size = size;
            return;
        }

        glfwSetWindowSize(native, static_cast<int>(size.width), static_cast<int>(size.height));
    }

    void GlfwWindowSystem::set_mode(WindowHandle window, WindowMode mode, u32 monitor) noexcept {
        GLFWwindow* const native        = get_native(window);
        WindowRecord&     record        = m_windows.get(window);
        const bool        is_fullscreen = glfwGetWindowMonitor(native) != nullptr;
        if (mode == WindowMode::BorderlessFullscreen) {
            GLFWmonitor* const target = find_monitor(monitor);
            if (target == nullptr) {
                WG_LOG_WARNING(LOG_PLATFORM, "Fullscreen needs a connected monitor");
                return;
            }

            enter_fullscreen(record, target);
        } else if (is_fullscreen) {
            glfwSetWindowMonitor(
                native,
                nullptr,
                record.windowed_x,
                record.windowed_y,
                static_cast<int>(record.windowed_size.width),
                static_cast<int>(record.windowed_size.height),
                GLFW_DONT_CARE
            );
        }
    }

    void GlfwWindowSystem::set_visible(WindowHandle window, bool is_visible) noexcept {
        GLFWwindow* const native = get_native(window);
        if (is_visible) {
            glfwShowWindow(native);
        } else {
            glfwHideWindow(native);
        }
    }

    void GlfwWindowSystem::set_cursor_mode(WindowHandle window, CursorMode mode) noexcept {
        GLFWwindow* const native      = get_native(window);
        WindowRecord&     record      = m_windows.get(window);
        const bool        is_captured = mode == CursorMode::Captured;
        const int         native_mode = is_captured                  ? GLFW_CURSOR_DISABLED
                                        : mode == CursorMode::Hidden ? GLFW_CURSOR_HIDDEN
                                                                     : GLFW_CURSOR_NORMAL;

        record.is_raw_input = is_captured && glfwRawMouseMotionSupported() != GLFW_FALSE;
        if (glfwRawMouseMotionSupported() != GLFW_FALSE) {
            glfwSetInputMode(native, GLFW_RAW_MOUSE_MOTION, record.is_raw_input ? GLFW_TRUE : GLFW_FALSE);
        }

        glfwSetInputMode(native, GLFW_CURSOR, native_mode);

        // Switching can move the cursor, which is not user motion.
        glfwGetCursorPos(native, &record.cursor_x, &record.cursor_y);
        record.has_cursor = true;
    }

    void GlfwWindowSystem::set_cursor_shape(WindowHandle window, CursorShape shape) noexcept {
        GLFWwindow* const native = get_native(window);
        WG_VERIFY(shape < CursorShape::Count);
        glfwSetCursor(native, m_cursors[static_cast<usize>(shape)]);
    }

    Span<const Monitor> GlfwWindowSystem::get_monitors() noexcept {
        verify_main_thread();
        m_monitors.clear();

        int                 count    = 0;
        GLFWmonitor** const monitors = glfwGetMonitors(&count);
        for (int i = 0; i < count && !m_monitors.full(); ++i) {
            Monitor monitor;
            monitor.name = glfwGetMonitorName(monitors[i]);
            glfwGetMonitorPos(monitors[i], &monitor.x, &monitor.y);
            glfwGetMonitorContentScale(monitors[i], &monitor.content_scale, nullptr);
            if (const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]); mode != nullptr) {
                monitor.size         = to_size(mode->width, mode->height);
                monitor.refresh_rate = static_cast<u32>(mode->refreshRate);
            }

            m_monitors.push_back(monitor);
        }

        return m_monitors.as_span();
    }

    Result<StringView> GlfwWindowSystem::get_key_name(Key key, Span<char> buffer) const noexcept {
        verify_main_thread();
        const int   native_key = to_glfw_key(key);
        const char* name       = native_key != GLFW_KEY_UNKNOWN ? glfwGetKeyName(native_key, 0) : nullptr;
        return try_format_to(buffer, "{}", name != nullptr ? StringView{name} : to_string(key));
    }

    Result<GamepadInfo> GlfwWindowSystem::get_gamepad_info(u32 slot) const noexcept {
        verify_main_thread();
        if (slot >= m_gamepads.size() || !m_gamepads[slot].is_connected) {
            return Status(StatusCode::NotFound);
        }

        const char* const name = glfwGetGamepadName(static_cast<int>(slot));
        const char* const guid = glfwGetJoystickGUID(static_cast<int>(slot));
        return GamepadInfo{
            .name  = name ? StringView(name) : StringView(),
            .brand = get_gamepad_brand(guid ? StringView(guid) : StringView()),
        };
    }

    Span<const Event> GlfwWindowSystem::pump_events() noexcept {
        verify_main_thread();
        glfwPollEvents();
        return finish_pump();
    }

    Span<const Event> GlfwWindowSystem::wait_events(Duration timeout) noexcept {
        verify_main_thread();
        WG_VERIFY(timeout >= Duration::zero());
        if (m_queue.empty()) {
            glfwWaitEventsTimeout(to_seconds(timeout));
        } else {
            glfwPollEvents();
        }

        return finish_pump();
    }

    void GlfwWindowSystem::wake_events() noexcept {
        glfwPostEmptyEvent();
    }

    void GlfwWindowSystem::verify_main_thread() const noexcept {
        WG_VERIFY(m_main_thread == get_current_thread_id(), "Use the window system on the thread that initialized it");
    }

    GLFWwindow* GlfwWindowSystem::get_native(WindowHandle window) const noexcept {
        verify_main_thread();
        return m_windows.get(window).native;
    }

    GLFWmonitor* GlfwWindowSystem::find_monitor(u32 index) const noexcept {
        int                 count    = 0;
        GLFWmonitor** const monitors = glfwGetMonitors(&count);
        if (count <= 0) {
            return nullptr;
        }

        return monitors[index < static_cast<u32>(count) ? index : 0];
    }

    void GlfwWindowSystem::enter_fullscreen(WindowRecord& record, GLFWmonitor* monitor) noexcept {
        const GLFWvidmode* const mode = glfwGetVideoMode(monitor);
        if (mode == nullptr) {
            return;
        }

        if (glfwGetWindowMonitor(record.native) == nullptr) {
            const bool is_changed = glfwGetWindowAttrib(record.native, GLFW_MAXIMIZED) != 0
                                    || glfwGetWindowAttrib(record.native, GLFW_ICONIFIED) != 0;
            if (is_changed) {
                glfwRestoreWindow(record.native);
            }

            if (has_window_positions()) {
                glfwGetWindowPos(record.native, &record.windowed_x, &record.windowed_y);
            }

            int width  = 0;
            int height = 0;
            glfwGetWindowSize(record.native, &width, &height);
            record.windowed_size = to_size(width, height);
        }

        // Keeping the desktop video mode makes the window borderless.
        glfwSetWindowMonitor(record.native, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        glfwFocusWindow(record.native);
    }

    void GlfwWindowSystem::push(WindowHandle window, EventType type) noexcept {
        m_queue.push(make_event(type, window, Clock::now()));
    }

    void GlfwWindowSystem::poll_gamepads() noexcept {
        if (!m_has_gamepads) {
            return;
        }

        for (u32 slot = 0; slot < m_gamepads.size(); ++slot) {
            Gamepad&         gamepad = m_gamepads[slot];
            GLFWgamepadstate state{};
            const bool       is_connected = glfwGetGamepadState(static_cast<int>(slot), &state) != GLFW_FALSE;
            if (is_connected != gamepad.is_connected) {
                gamepad              = {};
                gamepad.is_connected = is_connected;

                Event event = make_event(
                    is_connected ? EventType::GamepadConnected : EventType::GamepadDisconnected,
                    {},
                    Clock::now()
                );
                event.gamepad = slot;
                m_queue.push(event);
            }

            if (!is_connected) {
                continue;
            }

            static_assert(static_cast<int>(GamepadButton::Count) == GLFW_GAMEPAD_BUTTON_LAST + 1);
            for (usize i = 0; i < gamepad.buttons.size(); ++i) {
                const bool is_pressed = state.buttons[i] == GLFW_PRESS;
                if (is_pressed != gamepad.buttons[i]) {
                    gamepad.buttons[i] = is_pressed;

                    Event event          = make_event(EventType::GamepadButtonChanged, {}, Clock::now());
                    event.gamepad_button = {slot, static_cast<GamepadButton>(i), is_pressed};
                    m_queue.push(event);
                }
            }

            static_assert(static_cast<int>(GamepadAxis::Count) == GLFW_GAMEPAD_AXIS_LAST + 1);
            for (usize i = 0; i < gamepad.axes.size(); ++i) {
                const bool is_trigger = static_cast<GamepadAxis>(i) >= GamepadAxis::LeftTrigger;
                const f32  value      = is_trigger ? (state.axes[i] + 1.0f) * 0.5f : state.axes[i];
                if (value != gamepad.axes[i]) {
                    gamepad.axes[i] = value;

                    Event event        = make_event(EventType::GamepadAxisChanged, {}, Clock::now());
                    event.gamepad_axis = {slot, static_cast<GamepadAxis>(i), value};
                    m_queue.push(event);
                }
            }
        }

        // Consumers reset their devices after losing events, so the next pump must report the full state again.
        if (m_queue.has_lost()) {
            m_gamepads = {};
        }
    }

    Span<const Event> GlfwWindowSystem::finish_pump() noexcept {
        poll_gamepads();
        return m_queue.publish();
    }

    GlfwWindowSystem::WindowRecord& GlfwWindowSystem::get_record(GLFWwindow* window) noexcept {
        return *static_cast<WindowRecord*>(glfwGetWindowUserPointer(window));
    }

    void GlfwWindowSystem::install_callbacks(GLFWwindow* window) noexcept {
        glfwSetWindowCloseCallback(window, [](GLFWwindow* native) {
            const WindowRecord& record = get_record(native);
            record.system->push(record.handle, EventType::WindowCloseRequested);
        });
        glfwSetWindowSizeCallback(window, [](GLFWwindow* native, int width, int height) {
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(EventType::WindowResized, record.handle, Clock::now());
            event.size                 = to_size(width, height);
            record.system->m_queue.push(event);
        });
        glfwSetFramebufferSizeCallback(window, [](GLFWwindow* native, int width, int height) {
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(EventType::WindowFramebufferResized, record.handle, Clock::now());
            event.size                 = to_size(width, height);
            record.system->m_queue.push(event);
        });
        glfwSetWindowContentScaleCallback(window, [](GLFWwindow* native, float scale, float) {
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(EventType::WindowScaleChanged, record.handle, Clock::now());
            event.scale                = scale;
            record.system->m_queue.push(event);
        });
        glfwSetWindowFocusCallback(window, [](GLFWwindow* native, int focused) {
            const WindowRecord& record = get_record(native);
            record.system->push(
                record.handle,
                focused != 0 ? EventType::WindowFocusGained : EventType::WindowFocusLost
            );
        });
        glfwSetWindowIconifyCallback(window, [](GLFWwindow* native, int iconified) {
            const WindowRecord& record = get_record(native);
            record.system->push(record.handle, iconified != 0 ? EventType::WindowMinimized : EventType::WindowRestored);
        });
        glfwSetWindowMaximizeCallback(window, [](GLFWwindow* native, int maximized) {
            const WindowRecord& record = get_record(native);
            record.system->push(record.handle, maximized != 0 ? EventType::WindowMaximized : EventType::WindowRestored);
        });
        glfwSetKeyCallback(window, [](GLFWwindow* native, int native_key, int, int action, int modifiers) {
            const WindowRecord& record = get_record(native);
            const Key           key    = from_glfw_key(native_key);
            if (key == Key::Unknown) {
                return;
            }

            const EventType type  = action == GLFW_PRESS    ? EventType::KeyPressed
                                    : action == GLFW_REPEAT ? EventType::KeyRepeated
                                                            : EventType::KeyReleased;
            Event           event = make_event(type, record.handle, Clock::now());
            event.key             = {key, from_glfw_modifiers(modifiers)};
            record.system->m_queue.push(event);
        });
        glfwSetCharCallback(window, [](GLFWwindow* native, unsigned int code) {
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(EventType::TextEntered, record.handle, Clock::now());
            event.text                 = static_cast<char32_t>(code);
            record.system->m_queue.push(event);
        });
        glfwSetCursorPosCallback(window, [](GLFWwindow* native, double x, double y) { on_mouse_move(native, x, y); });
        glfwSetCursorEnterCallback(window, [](GLFWwindow* native, int entered) {
            WindowRecord& record = get_record(native);
            record.has_cursor    = false;
            record.system->push(record.handle, entered != 0 ? EventType::MouseEntered : EventType::MouseLeft);
        });
        glfwSetMouseButtonCallback(window, [](GLFWwindow* native, int button, int action, int modifiers) {
            static_assert(static_cast<int>(MouseButton::Count) == GLFW_MOUSE_BUTTON_LAST + 1);
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(
                action == GLFW_PRESS ? EventType::MouseButtonPressed : EventType::MouseButtonReleased,
                record.handle,
                Clock::now()
            );
            event.mouse_button = {static_cast<MouseButton>(button), from_glfw_modifiers(modifiers)};
            record.system->m_queue.push(event);
        });
        glfwSetScrollCallback(window, [](GLFWwindow* native, double x, double y) {
            const WindowRecord& record = get_record(native);
            Event               event  = make_event(EventType::MouseWheel, record.handle, Clock::now());
            event.wheel                = {static_cast<f32>(x), static_cast<f32>(y)};
            record.system->m_queue.push(event);
        });
        glfwSetDropCallback(window, [](GLFWwindow* native, int count, const char** paths) {
            const WindowRecord& record = get_record(native);
            const TimePoint     time   = Clock::now();
            for (int i = 0; i < count; ++i) {
                record.system->m_queue.push_file_drop(record.handle, time, paths[i]);
            }
        });
    }

    void GlfwWindowSystem::on_monitor(GLFWmonitor*, int) noexcept {
        active_system->push({}, EventType::MonitorsChanged);
    }

    void GlfwWindowSystem::on_mouse_move(GLFWwindow* window, f64 x, f64 y) noexcept {
        WindowRecord& record = get_record(window);
        Event         event  = make_event(
            record.is_raw_input ? EventType::MouseRawMoved : EventType::MouseMoved,
            record.handle,
            Clock::now()
        );
        event.motion = {};
        if (!record.is_raw_input) {
            event.motion.x = static_cast<f32>(x);
            event.motion.y = static_cast<f32>(y);
        }

        if (record.has_cursor) {
            event.motion.delta_x = static_cast<f32>(x - record.cursor_x);
            event.motion.delta_y = static_cast<f32>(y - record.cursor_y);
        }

        record.cursor_x   = x;
        record.cursor_y   = y;
        record.has_cursor = true;
        record.system->m_queue.push(event);
    }

} // namespace wmoge::platform
