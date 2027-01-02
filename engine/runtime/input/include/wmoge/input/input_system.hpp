// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/config/player_file.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/input/control.hpp>
#include <wmoge/input/input_files.hpp>
#include <wmoge/input/input_settings.generated.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/event.hpp>
#include <wmoge/platform/window.hpp>

namespace wmoge {

    namespace config {
        class Settings;
        struct Line;
    } // namespace config

    namespace io {
        class AsyncIo;
        class FileSystem;
    } // namespace io

    namespace platform {
        class WindowSystem;
    } // namespace platform

} // namespace wmoge

namespace wmoge::input {

    struct InputSystemDesc {
        InputLoader* loader = nullptr; ///< Required until `initialize` returns.

        /** @brief Supplies names of keys and gamepads. Without it, keys have the names of files. */
        const platform::WindowSystem* window_system = nullptr;

        StringView player_file = "user:/input.cfg"; ///< Changes of the player. Empty for none.
    };

    /** @brief Values of one action in the current frame. */
    struct ActionState {
        StringId   name; ///< `set.action`.
        ActionKind kind          = ActionKind::Button;
        bool       is_active     = false; ///< The button is held or switched on.
        bool       is_pressed    = false; ///< Became active in this frame.
        bool       is_released   = false; ///< Stopped being active in this frame.
        f32        held_time     = 0.0f;  ///< Seconds since the press while active.
        f32        hold_progress = 0.0f;  ///< Part of the time of `Hold` that has passed, from 0 to 1.
        Vec2       value;                 ///< Number in `x`, direction, or angle in radians. Right and up are positive.
    };

    /** @brief Device that the player used last. */
    struct ActiveDevice {
        DeviceKind             kind  = DeviceKind::KeyboardMouse;
        platform::GamepadBrand brand = platform::GamepadBrand::Generic;

        constexpr bool operator==(const ActiveDevice&) const noexcept = default;
    };

    /** @brief What to do if another action of the set already uses a binding. */
    enum class ConflictRule : u8 {
        Fail,
        Swap,    ///< The other action receives the previous binding.
        Replace, ///< The other action loses its binding.
    };

    struct CaptureResult {
        Binding  binding;
        StringId conflict;          ///< Action that already uses it, or null.
        u32      conflict_slot = 0; ///< Slot of that action.
    };

    /** @brief Strength of both motors from 0 to 1. */
    struct VibrationDesc {
        f32 strong   = 0.0f;
        f32 weak     = 0.0f;
        f32 duration = 0.0f; ///< Seconds. Only for `play_vibration`.
    };

    struct VibrationHandle {
        u32 value = 0;
    };

    /**
     * @brief Turns events of keyboard, mouse and gamepads into actions of the game.
     *
     * Pass all events of a frame to `process`, then call `update` once. Values stay the same until the next update.
     * Nothing is allocated after initialization. Unknown names of actions, sets and layouts are programming errors.
     *
     * @par Thread safety
     * Use only the main thread.
     */
    class InputSystem {
    public:
        WG_ENGINE_API InputSystem(
            Allocator&              allocator,
            io::FileSystem&         files,
            io::AsyncIo&            async_io,
            const config::Settings& settings
        ) noexcept;
        ~InputSystem() { shutdown(); }

        InputSystem(const InputSystem&)            = delete;
        InputSystem& operator=(const InputSystem&) = delete;

        /** @brief Read all files. Log all their errors and return InvalidArgument if there are any. */
        WG_ENGINE_API Status initialize(const InputSystemDesc& desc) noexcept;

        /** @brief Finish saving the changes of the player. */
        void shutdown() noexcept { m_player_file.shutdown(); }

        /** @brief Take over sensitivity, dead zone, times and layouts. Changed layouts release all actions. */
        WG_ENGINE_API void apply_settings(const InputSettings& settings) noexcept;

        // Action sets

        /** @brief Put a set on top of the others. It must not be active yet. */
        WG_ENGINE_API void push_set(StringId set) noexcept;

        /** @brief Remove an active set from any position. */
        WG_ENGINE_API void remove_set(StringId set) noexcept;

        /** @brief Whether the set is on the stack, even if one above it blocks it. */
        [[nodiscard]] WG_ENGINE_API bool has_set(StringId set) const noexcept;

        /** @brief Return the cursor mode of the highest set that states one. */
        [[nodiscard]] WG_ENGINE_API platform::CursorMode get_cursor_mode() const noexcept;

        // Frame

        /** @brief Take one event. A consumed one starts no action, but its releases still count. */
        WG_ENGINE_API void process(const platform::Event& event, bool is_consumed = false) noexcept;

        /**
         * @brief Calculate the values of all actions from the events since the last call.
         * @param elapsed Real time since the previous frame, for sticks.
         * @param now     Time at or after the last event, for `Hold` and `Tap`.
         */
        WG_ENGINE_API void update(platform::Duration elapsed, platform::TimePoint now) noexcept;

        /** @brief Release all actions, set all axes to zero and cancel a capture. Held keys must be pressed again. */
        WG_ENGINE_API void release_all() noexcept;

        // Actions, by names such as "gameplay.interact"

        [[nodiscard]] bool is_active(StringId action) const noexcept { return get_button(action).is_active; }
        [[nodiscard]] bool is_pressed(StringId action) const noexcept { return get_button(action).is_pressed; }
        [[nodiscard]] bool is_released(StringId action) const noexcept { return get_button(action).is_released; }
        [[nodiscard]] f32 get_held_time(StringId action) const noexcept { return get_button(action).held_time; }
        [[nodiscard]] f32 get_hold_progress(StringId action) const noexcept { return get_button(action).hold_progress; }

        [[nodiscard]] f32 get_axis(StringId action) const noexcept { return get_value(action, ActionKind::Axis).x; }

        /** @brief Return a direction. Right and up are positive. */
        [[nodiscard]] Vec2 get_axis2d(StringId action) const noexcept { return get_value(action, ActionKind::Axis2D); }

        /** @brief Return the angles in radians turned in this frame. Right and up are positive. */
        [[nodiscard]] Vec2 get_look(StringId action) const noexcept { return get_value(action, ActionKind::Look); }

        /** @brief Switch a button with the mode Toggle off in the next update. */
        WG_ENGINE_API void reset_toggle(StringId action) noexcept;

        /** @brief Return all actions, for copying them into a world. */
        [[nodiscard]] Span<const ActionState> get_actions() const noexcept { return m_states.as_span(); }

        // Devices

        /** @brief Return the device used last. Small movements do not change it. */
        [[nodiscard]] ActiveDevice get_active_device() const noexcept { return m_active_device; }

        /** @brief Whether the gamepad in use was disconnected in this frame. */
        [[nodiscard]] bool was_gamepad_lost() const noexcept { return m_was_gamepad_lost; }

        // Bindings. A slot is one of up to two keys of an action, or a direction in the order up, down, left, right.

        /** @brief Return the binding of the active layout for the device used last, or an empty one. */
        [[nodiscard]] Binding get_binding(StringId action, u32 slot = 0) const noexcept {
            return get_binding(action, slot, m_active_device.kind);
        }

        [[nodiscard]] WG_ENGINE_API Binding get_binding(StringId action, u32 slot, DeviceKind device) const noexcept;

        /** @brief Write the name of a control for the player. Keys have the letter of the player's own keyboard. */
        [[nodiscard]] WG_ENGINE_API Result<StringView>
        get_display_name(Control control, Span<char> buffer) const noexcept;

        /**
         * @brief Wait for keys of a device and take them on their release. No action fires meanwhile.
         *
         * Escape or five seconds without a key cancel it. Return AccessDenied for a locked action and InvalidArgument
         * if the slot cannot have a key, such as one with a stick.
         */
        WG_ENGINE_API Status begin_capture(StringId action, u32 slot, DeviceKind device) noexcept;

        Status begin_capture(StringId action, u32 slot = 0) noexcept {
            return begin_capture(action, slot, m_active_device.kind);
        }

        [[nodiscard]] bool is_capturing() const noexcept { return m_capture.is_running; }

        /** @brief Return the captured keys. Available only in the frame in which the capture finished. */
        [[nodiscard]] const Optional<CaptureResult>& get_capture_result() const noexcept { return m_capture_result; }

        /**
         * @brief Change a binding in the active layout of its device.
         *
         * Return AccessDenied if this or the conflicting action is locked, and InvalidArgument if the slot cannot have
         * the binding or, with ConflictRule::Fail, another action uses it. Nothing changes then.
         */
        WG_ENGINE_API Status
        set_binding(StringId action, u32 slot, const Binding& binding, ConflictRule rule = ConflictRule::Fail) noexcept;

        /** @brief Restore the default bindings of a layout. */
        WG_ENGINE_API void reset_bindings(StringId layout) noexcept;

        /** @brief Choose whether a button must be held. */
        WG_ENGINE_API void set_button_mode(StringId action, ButtonMode mode) noexcept;
        [[nodiscard]] WG_ENGINE_API ButtonMode get_button_mode(StringId action) const noexcept;

        /** @brief Write all changes to the file of the player in the background. */
        void save_bindings() noexcept { m_player_file.save(); }

        /** @brief Return the result of the last finished write. */
        [[nodiscard]] Status get_save_status() const noexcept { return m_player_file.get_save_status(); }
        [[nodiscard]] bool is_saving() const noexcept { return m_player_file.is_saving(); }

        // Vibration has no effect yet, because GLFW cannot control the motors.

        /** @brief Vibrate for a time. If several effects run, the strongest value counts. */
        void play_vibration(const VibrationDesc&) noexcept {}

        /** @brief Vibrate until `stop_vibration`. */
        [[nodiscard]] VibrationHandle start_vibration(const VibrationDesc&) noexcept { return {++m_vibration_count}; }
        void set_vibration(VibrationHandle, const VibrationDesc&) noexcept {}
        void stop_vibration(VibrationHandle) noexcept {}

    private:
        static constexpr usize DEVICE_COUNT = 2;
        static constexpr usize MAX_GAMEPADS = 16;
        static constexpr usize BUTTON_COUNT = 160; ///< Keys, mouse buttons, gamepad buttons and triggers.
        static constexpr usize AXIS_COUNT   = static_cast<usize>(platform::GamepadAxis::Count);
        static constexpr u32   NONE         = ~0u;

        struct SetInfo {
            StringView                     text;
            StringId                       name;
            Optional<platform::CursorMode> cursor;
            bool                           is_pass_through = false;
            bool                           is_working      = false; ///< Active and not blocked by a set above it.
            u32                            first           = 0;     ///< First action.
            u32                            count           = 0;
        };

        /** @brief State of an action between updates. */
        struct ActionInfo {
            StringView          text;
            u32                 set          = 0;
            ActionKind          kind         = ActionKind::Button;
            ButtonMode          default_mode = ButtonMode::Hold;
            ButtonMode          mode         = ButtonMode::Hold;
            bool                is_locked    = false;
            bool                is_on        = false; ///< Switched on, for ButtonMode::Toggle.
            bool                is_fired     = false; ///< Became active since the last update.
            u8                  active_count = 0;     ///< Slots that keep the button active.
            platform::TimePoint fire_time;
            Vec2                movement; ///< Of mouse or wheel since the last update.
        };

        struct LayoutInfo {
            StringView text;
            StringId   name;
            DeviceKind device = DeviceKind::KeyboardMouse;
        };

        enum class Phase : u8 {
            Idle,
            Waiting, ///< The key is held, but the trigger has not fired.
            Tapped,  ///< The key was released, and a second press would cancel the tap.
            Active,
        };

        /** @brief State of the trigger of one slot. */
        struct Run {
            Phase               phase           = Phase::Idle;
            u8                  button          = 0; ///< Key that started it.
            bool                has_first_press = false;
            platform::TimePoint press_time;
            platform::TimePoint first_press_time; ///< Of a double tap.
        };

        /** @brief Which set received the press of a key, and with how many held keys. */
        struct Owner {
            u32 set        = NONE;
            u32 held_count = 0;

            constexpr bool operator==(const Owner&) const noexcept = default;
        };

        struct ButtonState {
            bool  is_down    = false;
            bool  is_touched = false; ///< Was pressed since the last update.
            Owner owner;
        };

        struct Gamepad {
            f32 raw[AXIS_COUNT]    = {}; ///< Last reported values.
            f32 values[AXIS_COUNT] = {}; ///< Without consumed movement.
        };

        struct Capture {
            bool                is_running = false;
            u32                 action     = 0;
            u32                 slot       = 0;
            DeviceKind          device     = DeviceKind::KeyboardMouse;
            Control             pressed[Binding::MAX_HELD + 1];
            u32                 count = 0;
            platform::TimePoint start;
            bool                has_start = false; ///< The time is known since the first update.
        };

        [[nodiscard]] Status create(const InputFiles& files) noexcept;
        void read_player_file() noexcept;
        void apply_line(const config::Line& line) noexcept;
        [[nodiscard]] bool apply_bindings(u32 layout, u32 action, StringView value) noexcept;
        [[nodiscard]] StringView format_player_file(Span<char> buffer) const noexcept;
        [[nodiscard]] usize get_max_player_file_size() const noexcept;

        [[nodiscard]] WG_ENGINE_API const ActionState& get_button(StringId action) const noexcept;
        [[nodiscard]] WG_ENGINE_API Vec2 get_value(StringId action, ActionKind kind) const noexcept;
        [[nodiscard]] u32 get_action(StringId name) const noexcept;
        [[nodiscard]] u32 get_set(StringId name) const noexcept;
        [[nodiscard]] u32 find_layout(StringId name) const noexcept;
        [[nodiscard]] u32 choose_layout(StringView name, StringView default_name, DeviceKind device) const noexcept;
        [[nodiscard]] Span<SlotDesc> get_slots(u32 layout, u32 action) noexcept;
        [[nodiscard]] Span<const SlotDesc> get_slots(u32 layout, u32 action) const noexcept;
        [[nodiscard]] Span<const SlotDesc> get_active_slots(DeviceKind device, u32 action) const noexcept;
        [[nodiscard]] Run& get_run(DeviceKind device, u32 action, u32 slot) noexcept;
        [[nodiscard]] bool can_bind(u32 layout, u32 action, u32 slot, const Binding& binding) const noexcept;
        [[nodiscard]] CaptureResult
        find_conflict(u32 layout, u32 action, u32 slot, const Binding& binding) const noexcept;

        template<typename Function>
        void for_each_match(Control control, const Owner& owner, Function function) noexcept;
        template<typename Function>
        void for_each_run(Function function) noexcept;

        void update_sets() noexcept;
        void reset_input() noexcept;
        void reset_action(u32 action) noexcept;
        void release_device(DeviceKind device) noexcept;

        [[nodiscard]] bool is_held(Control control) const noexcept;
        [[nodiscard]] bool are_held(const Binding& binding) const noexcept;
        [[nodiscard]] Owner resolve(Control control, bool only_axes = false) const noexcept;
        void press(Control control, platform::TimePoint time) noexcept;
        void release(Control control, platform::TimePoint time) noexcept;
        void move(Control control, Vec2 movement) noexcept;
        void fire(u32 action, Run& run, platform::TimePoint time) noexcept;
        void end(u32 action, Run& run) noexcept;
        void cancel_held(const Binding& binding) noexcept;
        [[nodiscard]] bool has_double_tap(DeviceKind device, u32 action, const Binding& binding) const noexcept;

        void use_device(DeviceKind kind) noexcept;
        void use_gamepad(u32 slot) noexcept;
        void process_gamepad_axis(
            const platform::GamepadAxisEvent& event,
            platform::TimePoint               time,
            bool                              is_consumed
        ) noexcept;
        [[nodiscard]] Vec2 get_stick(u8 stick) const noexcept;

        void capture_press(Control control) noexcept;
        void capture_release(Control control) noexcept;

        void update_triggers(platform::TimePoint now) noexcept;
        void update_gamepad_axes(f32 elapsed) noexcept;
        void update_keys() noexcept;
        void update_states(platform::TimePoint now) noexcept;

    private:
        Allocator&              m_allocator;
        io::FileSystem&         m_files;
        const config::Settings& m_settings;
        config::PlayerFile      m_player_file;
        InputSystemDesc         m_desc;

        Array<char>        m_text; ///< Names of sets, actions and layouts.
        Array<SetInfo>     m_sets;
        Array<ActionInfo>  m_actions;
        Array<ActionState> m_states; ///< Parallel to the actions.
        Array<LayoutInfo>  m_layouts;
        Array<SlotDesc>    m_slots;         ///< By layout, action and slot.
        Array<SlotDesc>    m_default_slots; ///< The same without changes of the player.
        Array<Run>         m_runs;          ///< By device, action and slot.
        Array<u32>         m_stack;         ///< Active sets, highest last.

        ButtonState m_buttons[BUTTON_COUNT];
        Gamepad     m_gamepads[MAX_GAMEPADS];
        u32         m_gamepad                      = NONE; ///< Slot of the gamepad in use.
        u32         m_active_layouts[DEVICE_COUNT] = {NONE, NONE};

        InputSettings           m_options;
        ActiveDevice            m_active_device;
        f32                     m_mouse_distance   = 0.0f; ///< Since the last update, to ignore small movements.
        bool                    m_was_gamepad_lost = false;
        bool                    m_lost_gamepad     = false; ///< Reported by the next update.
        Capture                 m_capture;
        Optional<CaptureResult> m_capture_result;
        Optional<CaptureResult> m_next_capture_result;
        u32                     m_vibration_count = 0;
    };

} // namespace wmoge::input
