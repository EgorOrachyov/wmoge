// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/input/input_system.hpp>
#include <wmoge/platform/window_system.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace wmoge::input {

    namespace {

        using platform::EventType;
        using platform::Key;

        constexpr f32 PI                 = std::numbers::pi_v<f32>;
        constexpr f32 MOUSE_ANGLE        = 0.1f * PI / 180.0f; ///< Per unit of movement at a sensitivity of one.
        constexpr f32 STICK_ANGLE        = PI;                 ///< Per second at a sensitivity of one.
        constexpr f32 PRESS_THRESHOLD    = 0.5f;               ///< Where a trigger counts as pressed.
        constexpr f32 RELEASE_THRESHOLD  = 0.4f;
        constexpr f32 MIN_MOUSE_DISTANCE = 10.0f; ///< In one frame, to change the device in use.
        constexpr f64 CAPTURE_TIME       = 5.0;   ///< Seconds without a key.
        constexpr u32 FIRST_MOUSE_BUTTON = 128;
        constexpr u32 FIRST_GAMEPAD      = FIRST_MOUSE_BUTTON + static_cast<u32>(platform::MouseButton::Count);
        constexpr u32 FIRST_TRIGGER      = FIRST_GAMEPAD + static_cast<u32>(platform::GamepadButton::Count);
        static_assert(static_cast<u32>(Key::Count) <= FIRST_MOUSE_BUTTON);

        constexpr Key SIDES[][2] = {
            {Key::LeftShift, Key::RightShift},
            {Key::LeftControl, Key::RightControl},
            {Key::LeftAlt, Key::RightAlt},
        };

        /** @brief Position of a control with two states. Modifiers without a side have none. */
        [[nodiscard]] constexpr u32 get_index(Control control) noexcept {
            switch (control.type) {
                case ControlType::MouseButton:
                    return FIRST_MOUSE_BUTTON + control.code;
                case ControlType::GamepadButton:
                    return FIRST_GAMEPAD + control.code;
                case ControlType::GamepadTrigger:
                    return FIRST_TRIGGER + control.code;
                default:
                    return control.code;
            }
        }

        [[nodiscard]] constexpr Control get_control(u32 index) noexcept {
            if (index < FIRST_MOUSE_BUTTON) {
                return {ControlType::Key, static_cast<u8>(index)};
            }

            if (index < FIRST_GAMEPAD) {
                return {ControlType::MouseButton, static_cast<u8>(index - FIRST_MOUSE_BUTTON)};
            }

            return index < FIRST_TRIGGER ? Control{ControlType::GamepadButton, static_cast<u8>(index - FIRST_GAMEPAD)}
                                         : Control{ControlType::GamepadTrigger, static_cast<u8>(index - FIRST_TRIGGER)};
        }

        [[nodiscard]] f64 get_seconds(platform::TimePoint begin, platform::TimePoint end) noexcept {
            return platform::to_seconds(end - begin);
        }

        [[nodiscard]] Vec2 limit_length(Vec2 value) noexcept {
            const f32 length = std::hypot(value.x, value.y);
            return length > 1.0f ? value * (1.0f / length) : value;
        }

        /** @brief Values outside of the dead zone start at zero. */
        [[nodiscard]] Vec2 apply_dead_zone(Vec2 value, f32 dead_zone) noexcept {
            const f32 length = std::hypot(value.x, value.y);
            if (length <= dead_zone || length == 0.0f) {
                return {};
            }

            const f32 zone = std::min(dead_zone, 0.99f);
            return value * ((std::min(length, 1.0f) - zone) / ((1.0f - zone) * length));
        }

        [[nodiscard]] Vec2 get_vector(Direction direction) noexcept {
            switch (direction) {
                case Direction::Up:
                    return {0.0f, 1.0f};
                case Direction::Down:
                    return {0.0f, -1.0f};
                case Direction::Left:
                    return {-1.0f, 0.0f};
                case Direction::Right:
                    return {1.0f, 0.0f};
                default:
                    return {};
            }
        }

        [[nodiscard]] Vec2 apply_slot(const SlotDesc& slot, Vec2 value) noexcept {
            return {value.x * slot.scale, value.y * (slot.invert ? -slot.scale : slot.scale)};
        }

    } // namespace

    // Action sets

    void InputSystem::push_set(StringId set) noexcept {
        WG_VERIFY(!has_set(set), "The action set is already active");
        m_stack.push_back(get_set(set));
        update_sets();
    }

    void InputSystem::remove_set(StringId set) noexcept {
        const auto found = std::ranges::find(m_stack, get_set(set));
        WG_VERIFY(found != m_stack.end(), "The action set is not active");
        m_stack.remove_at(static_cast<usize>(found - m_stack.begin()));
        update_sets();
    }

    bool InputSystem::has_set(StringId set) const noexcept {
        return std::ranges::find(m_stack, get_set(set)) != m_stack.end();
    }

    platform::CursorMode InputSystem::get_cursor_mode() const noexcept {
        for (usize i = m_stack.size(); i-- > 0;) {
            if (const auto& cursor = m_sets[m_stack[i]].cursor) {
                return *cursor;
            }
        }

        return platform::CursorMode::Normal;
    }

    void InputSystem::update_sets() noexcept {
        for (usize i = 0; i < m_sets.size(); ++i) {
            SetInfo& set        = m_sets[i];
            bool     is_working = false;
            for (usize j = m_stack.size(); j-- > 0;) {
                if (m_stack[j] == i) {
                    is_working = true;
                    break;
                }

                if (!m_sets[m_stack[j]].is_pass_through) {
                    break;
                }
            }

            if (set.is_working && !is_working) {
                for (u32 action = set.first; action < set.first + set.count; ++action) {
                    reset_action(action);
                }
            }

            set.is_working = is_working;
        }

        // Buttons need a new press, but axes continue with the keys that are held.
        for (u32 i = 0; i < BUTTON_COUNT; ++i) {
            ButtonState& button = m_buttons[i];
            button.is_touched   = false;
            if (button.is_down && (button.owner.set == NONE || !m_sets[button.owner.set].is_working)) {
                button.owner = resolve(get_control(i), true);
            }
        }
    }

    // Events

    void InputSystem::process(const platform::Event& event, bool is_consumed) noexcept {
        const auto take_button = [&](Control control, bool is_pressed) {
            if (is_pressed) {
                use_device(control.get_device());
                if (!is_consumed) {
                    press(control, event.time);
                }
            } else {
                release(control, event.time);
            }
        };

        switch (event.type) {
            case EventType::KeyPressed:
            case EventType::KeyReleased:
                if (event.key.key != Key::Unknown) {
                    take_button(Control::key(event.key.key), event.type == EventType::KeyPressed);
                }
                break;
            case EventType::MouseButtonPressed:
            case EventType::MouseButtonReleased:
                take_button(
                    Control::mouse_button(event.mouse_button.button),
                    event.type == EventType::MouseButtonPressed
                );
                break;
            case EventType::MouseMoved:
            case EventType::MouseRawMoved:
                m_mouse_distance += std::abs(event.motion.delta_x) + std::abs(event.motion.delta_y);
                if (m_mouse_distance >= MIN_MOUSE_DISTANCE) {
                    use_device(DeviceKind::KeyboardMouse);
                }

                if (!is_consumed) {
                    move({ControlType::MouseMotion, 0}, {event.motion.delta_x, -event.motion.delta_y});
                }
                break;
            case EventType::MouseWheel:
                use_device(DeviceKind::KeyboardMouse);
                if (!is_consumed) {
                    move({ControlType::MouseWheel, 0}, {event.wheel.x, event.wheel.y});
                }
                break;
            case EventType::GamepadConnected:
                if (event.gamepad < MAX_GAMEPADS) {
                    m_gamepads[event.gamepad] = {};
                    if (m_gamepad == NONE) {
                        use_gamepad(event.gamepad);
                    }
                }
                break;
            case EventType::GamepadDisconnected:
                if (event.gamepad < MAX_GAMEPADS && event.gamepad == m_gamepad) {
                    release_device(DeviceKind::Gamepad);
                    m_gamepad      = NONE;
                    m_lost_gamepad = m_active_device.kind == DeviceKind::Gamepad;
                    use_device(DeviceKind::KeyboardMouse);
                }
                break;
            case EventType::GamepadButtonChanged: {
                const platform::GamepadButtonEvent& change = event.gamepad_button;
                if (change.gamepad >= MAX_GAMEPADS) {
                    break;
                }

                if (change.is_pressed) {
                    use_gamepad(change.gamepad);
                }

                if (change.gamepad == m_gamepad) {
                    take_button(Control::gamepad_button(change.button), change.is_pressed);
                }
                break;
            }
            case EventType::GamepadAxisChanged:
                process_gamepad_axis(event.gamepad_axis, event.time, is_consumed);
                break;
            case EventType::WindowFocusLost:
                release_all();
                break;
            case EventType::EventsLost:
                // Connected gamepads report themselves again.
                release_all();
                std::ranges::fill(m_gamepads, Gamepad{});
                m_gamepad = NONE;
                break;
            default:
                break;
        }
    }

    void InputSystem::process_gamepad_axis(
        const platform::GamepadAxisEvent& event,
        platform::TimePoint               time,
        bool                              is_consumed
    ) noexcept {
        if (event.gamepad >= MAX_GAMEPADS) {
            return;
        }

        const usize axis     = static_cast<usize>(event.axis);
        Gamepad&    gamepad  = m_gamepads[event.gamepad];
        const f32   previous = std::exchange(gamepad.raw[axis], event.value);
        // Movement back to the center always counts, so nothing gets stuck.
        if (!is_consumed || std::abs(event.value) < std::abs(gamepad.values[axis])) {
            gamepad.values[axis] = event.value;
        }

        const bool is_pressed = std::abs(event.value) > PRESS_THRESHOLD && std::abs(previous) <= PRESS_THRESHOLD;
        if (is_pressed || m_gamepad == NONE) {
            use_gamepad(event.gamepad);
        }

        if (is_pressed) {
            use_device(DeviceKind::Gamepad);
        }

        if (event.gamepad != m_gamepad || event.axis < platform::GamepadAxis::LeftTrigger) {
            return;
        }

        const Control trigger{
            ControlType::GamepadTrigger,
            static_cast<u8>(axis - static_cast<usize>(platform::GamepadAxis::LeftTrigger))
        };
        if (is_pressed && !is_consumed) {
            press(trigger, time);
        } else if (event.value < RELEASE_THRESHOLD) {
            release(trigger, time);
        }
    }

    void InputSystem::use_device(DeviceKind kind) noexcept {
        if (m_active_device.kind == kind) {
            return;
        }

        m_active_device = {.kind = kind};
        if (kind == DeviceKind::Gamepad && m_desc.window_system) {
            if (const auto info = m_desc.window_system->get_gamepad_info(m_gamepad)) {
                m_active_device.brand = info.value().brand;
            }
        }
    }

    void InputSystem::use_gamepad(u32 slot) noexcept {
        if (slot == m_gamepad) {
            return;
        }

        if (m_gamepad != NONE) {
            release_device(DeviceKind::Gamepad);
        }

        // Ask for the brand again.
        const DeviceKind kind = std::exchange(m_active_device.kind, DeviceKind::KeyboardMouse);
        m_gamepad             = slot;
        use_device(kind);
    }

    void InputSystem::release_all() noexcept {
        m_capture.is_running = false;
        reset_input();
    }

    void InputSystem::reset_input() noexcept {
        for (u32 i = 0; i < m_actions.size(); ++i) {
            reset_action(i);
        }

        std::ranges::fill(m_buttons, ButtonState{});
        for (Gamepad& gamepad : m_gamepads) {
            std::ranges::fill(gamepad.values, 0.0f);
        }
    }

    void InputSystem::reset_action(u32 action) noexcept {
        ActionInfo& info  = m_actions[action];
        info.is_on        = false;
        info.is_fired     = false;
        info.active_count = 0;
        info.movement     = {};
        for (const DeviceKind device : {DeviceKind::KeyboardMouse, DeviceKind::Gamepad}) {
            for (u32 slot = 0; slot < MAX_SLOTS_PER_ACTION; ++slot) {
                get_run(device, action, slot) = {};
            }
        }
    }

    void InputSystem::release_device(DeviceKind device) noexcept {
        for_each_run([&](u32 action, const SlotDesc&, Run& run, DeviceKind run_device) {
            if (run_device == device) {
                end(action, run);
            }
        });
        for (u32 i = 0; i < BUTTON_COUNT; ++i) {
            if (get_control(i).get_device() == device) {
                m_buttons[i] = {};
            }
        }
    }

    // Matching

    /** @brief Call a function with all slots of a set that a control triggers with the given number of held keys. */
    template<typename Function>
    void InputSystem::for_each_match(Control control, const Owner& owner, Function function) noexcept {
        const DeviceKind device = control.get_device();
        const u32        layout = m_active_layouts[static_cast<usize>(device)];
        if (owner.set == NONE || layout == NONE) {
            return;
        }

        const SetInfo& set = m_sets[owner.set];
        for (u32 action = set.first; action < set.first + set.count; ++action) {
            const Span<const SlotDesc> slots = get_slots(layout, action);
            for (u32 i = 0; i < slots.size(); ++i) {
                const Binding& binding = slots[i].binding;
                if (!binding.empty() && binding.control.overlaps(control)
                    && binding.get_held_count() == owner.held_count && are_held(binding)) {
                    function(action, slots[i], get_run(device, action, i));
                }
            }
        }
    }

    template<typename Function>
    void InputSystem::for_each_run(Function function) noexcept {
        for (const DeviceKind device : {DeviceKind::KeyboardMouse, DeviceKind::Gamepad}) {
            const u32 layout = m_active_layouts[static_cast<usize>(device)];
            for (u32 action = 0; layout != NONE && action < m_actions.size(); ++action) {
                const Span<const SlotDesc> slots = get_slots(layout, action);
                for (u32 i = 0; i < slots.size(); ++i) {
                    if (Run& run = get_run(device, action, i); run.phase != Phase::Idle) {
                        function(action, slots[i], run, device);
                    }
                }
            }
        }
    }

    bool InputSystem::is_held(Control control) const noexcept {
        if (control.type == ControlType::ModifierKey) {
            return std::ranges::any_of(SIDES[control.code], [&](Key key) {
                return m_buttons[get_index(Control::key(key))].is_down;
            });
        }

        return m_buttons[get_index(control)].is_down;
    }

    bool InputSystem::are_held(const Binding& binding) const noexcept {
        return std::ranges::all_of(binding.held, [&](Control control) {
            return control.type == ControlType::None || is_held(control);
        });
    }

    /** @brief Find the highest set that uses a control and the longest combination in it. */
    InputSystem::Owner InputSystem::resolve(Control control, bool only_axes) const noexcept {
        const DeviceKind device = control.get_device();
        for (usize i = m_stack.size(); i-- > 0;) {
            const SetInfo& set = m_sets[m_stack[i]];
            if (!set.is_working) {
                break;
            }

            Owner owner;
            for (u32 action = set.first; action < set.first + set.count; ++action) {
                if (only_axes && m_actions[action].kind == ActionKind::Button) {
                    continue;
                }

                for (const SlotDesc& slot : get_active_slots(device, action)) {
                    const Binding& binding = slot.binding;
                    if (!binding.empty() && binding.control.overlaps(control) && are_held(binding)) {
                        owner.set        = m_stack[i];
                        owner.held_count = std::max(owner.held_count, binding.get_held_count());
                    }
                }
            }

            if (owner.set != NONE) {
                return owner;
            }
        }

        return {};
    }

    // Keys and triggers

    void InputSystem::press(Control control, platform::TimePoint time) noexcept {
        if (m_capture.is_running) {
            capture_press(control);
            return;
        }

        const u32    index  = get_index(control);
        ButtonState& button = m_buttons[index];
        if (button.is_down) {
            return;
        }

        button.is_down    = true;
        button.is_touched = true;
        button.owner      = resolve(control);

        bool is_second_press = false;
        for_each_match(control, button.owner, [&](u32 action, const SlotDesc& slot, Run& run) {
            cancel_held(slot.binding);
            if (m_actions[action].kind != ActionKind::Button || slot.trigger != Trigger::DoubleTap) {
                return;
            }

            const f64 longest_time = static_cast<f64>(m_options.double_tap_time);
            if (run.has_first_press && get_seconds(run.first_press_time, time) <= longest_time) {
                is_second_press     = true;
                run.has_first_press = false;
                run.button          = static_cast<u8>(index);
                fire(action, run, time);
            } else {
                run.has_first_press  = true;
                run.first_press_time = time;
            }
        });
        for_each_match(control, button.owner, [&](u32 action, const SlotDesc& slot, Run& run) {
            if (m_actions[action].kind != ActionKind::Button || slot.trigger == Trigger::DoubleTap) {
                return;
            }

            if (run.phase == Phase::Tapped && !is_second_press) {
                fire(action, run, time); // The time for a second press had passed before this one.
            }

            end(action, run);
            if (slot.trigger == Trigger::Tap && is_second_press) {
                return;
            }

            run.button     = static_cast<u8>(index);
            run.press_time = time;
            if (slot.trigger == Trigger::Press) {
                fire(action, run, time);
            } else {
                run.phase = Phase::Waiting;
            }
        });
    }

    void InputSystem::release(Control control, platform::TimePoint time) noexcept {
        if (m_capture.is_running) {
            capture_release(control);
            return;
        }

        const u32    index  = get_index(control);
        ButtonState& button = m_buttons[index];
        if (!button.is_down) {
            return;
        }

        button.is_down = false;
        for_each_run([&](u32 action, const SlotDesc& slot, Run& run, DeviceKind device) {
            if (run.phase == Phase::Tapped) {
                return;
            }

            if (run.button != index) {
                if (!are_held(slot.binding)) {
                    end(action, run);
                }

                return;
            }

            if (run.phase == Phase::Waiting) {
                const bool is_long = get_seconds(run.press_time, time) >= static_cast<f64>(m_options.hold_time);
                if (slot.trigger == Trigger::Tap && !is_long && has_double_tap(device, action, slot.binding)) {
                    run.phase = Phase::Tapped;
                    return;
                }

                // A frame can be longer than the time of Hold.
                if (is_long == (slot.trigger == Trigger::Hold)) {
                    fire(action, run, time);
                }
            }

            end(action, run);
        });
    }

    void InputSystem::fire(u32 action, Run& run, platform::TimePoint time) noexcept {
        ActionInfo& info = m_actions[action];
        run.phase        = Phase::Active;
        info.fire_time   = time;
        if (info.mode == ButtonMode::Toggle) {
            info.is_on    = !info.is_on;
            info.is_fired = info.is_on;
        } else {
            info.is_fired = true;
            ++info.active_count;
        }
    }

    /** @brief Stop a trigger. The action is released unless another key keeps it active. */
    void InputSystem::end(u32 action, Run& run) noexcept {
        ActionInfo& info = m_actions[action];
        if (run.phase == Phase::Active && info.mode == ButtonMode::Hold) {
            --info.active_count;
        }

        run.phase = Phase::Idle;
    }

    /** @brief Cancel waiting triggers of keys that were held for a combination. */
    void InputSystem::cancel_held(const Binding& binding) noexcept {
        if (!binding.get_held_count()) {
            return;
        }

        const DeviceKind device = binding.control.get_device();
        for (u32 action = 0; action < m_actions.size(); ++action) {
            const Span<const SlotDesc> slots = get_active_slots(device, action);
            for (u32 i = 0; i < slots.size(); ++i) {
                const Control control = slots[i].binding.control;
                const bool    is_used =
                    control.type != ControlType::None && std::ranges::any_of(binding.held, [&](Control held) {
                        return held.overlaps(control) && is_held(control);
                    });
                if (is_used) {
                    Run& run            = get_run(device, action, i);
                    run.has_first_press = false;
                    if (run.phase == Phase::Waiting) {
                        run.phase = Phase::Idle;
                    }
                }
            }
        }
    }

    bool InputSystem::has_double_tap(DeviceKind device, u32 action, const Binding& binding) const noexcept {
        const SetInfo& set = m_sets[m_actions[action].set];
        for (u32 other = set.first; other < set.first + set.count; ++other) {
            for (const SlotDesc& slot : get_active_slots(device, other)) {
                if (slot.trigger == Trigger::DoubleTap && slot.binding.overlaps(binding)) {
                    return true;
                }
            }
        }

        return false;
    }

    /** @brief Add the movement of mouse or wheel to the actions that use it. */
    void InputSystem::move(Control control, Vec2 movement) noexcept {
        if (m_capture.is_running) {
            return;
        }

        for_each_match(control, resolve(control), [&](u32 action, const SlotDesc& slot, Run&) {
            cancel_held(slot.binding);
            m_actions[action].movement += apply_slot(slot, movement);
        });
    }

    // Update

    void InputSystem::update(platform::Duration elapsed, platform::TimePoint now) noexcept {
        WG_PROFILE_SCOPE("update input");
        m_was_gamepad_lost = std::exchange(m_lost_gamepad, false);
        m_capture_result   = std::exchange(m_next_capture_result, {});
        if (m_capture.is_running) {
            if (!m_capture.has_start || m_capture.count) {
                m_capture.has_start = true;
                m_capture.start     = now;
            }

            m_capture.is_running = get_seconds(m_capture.start, now) < CAPTURE_TIME;
        }

        for (ActionState& state : m_states) {
            state.value         = {};
            state.hold_progress = 0.0f;
        }

        update_triggers(now);
        update_gamepad_axes(static_cast<f32>(platform::to_seconds(elapsed)));
        update_keys();
        update_states(now);
        m_mouse_distance = 0.0f;
        m_player_file.update();
    }

    void InputSystem::update_triggers(platform::TimePoint now) noexcept {
        for_each_run([&](u32 action, const SlotDesc& slot, Run& run, DeviceKind) {
            f32&      progress  = m_states[action].hold_progress;
            const f64 hold_time = static_cast<f64>(m_options.hold_time);
            const f64 seconds   = get_seconds(run.press_time, now);
            if (run.phase == Phase::Waiting && slot.trigger == Trigger::Hold) {
                progress = std::max(progress, std::clamp(static_cast<f32>(seconds / hold_time), 0.0f, 1.0f));
                if (seconds >= hold_time) {
                    fire(action, run, now);
                }
            } else if (run.phase == Phase::Active && slot.trigger == Trigger::Hold) {
                progress = 1.0f;
            } else if (run.phase == Phase::Tapped && seconds > static_cast<f64>(m_options.double_tap_time)) {
                fire(action, run, now);
                end(action, run);
            }
        });
    }

    Vec2 InputSystem::get_stick(u8 stick) const noexcept {
        const auto& values = m_gamepads[m_gamepad].values;
        return {values[stick * 2], -values[stick * 2 + 1]};
    }

    void InputSystem::update_gamepad_axes(f32 elapsed) noexcept {
        if (m_gamepad == NONE || m_capture.is_running) {
            return;
        }

        for (u8 stick = 0; stick < 2; ++stick) {
            const Control control{ControlType::GamepadStick, stick};
            for_each_match(control, resolve(control), [&](u32 action, const SlotDesc& slot, Run&) {
                const f32  dead_zone = slot.dead_zone < 0.0f ? m_options.stick_dead_zone : slot.dead_zone;
                const Vec2 value     = apply_dead_zone(get_stick(stick), dead_zone);
                if (value == Vec2()) {
                    return;
                }

                cancel_held(slot.binding);
                const bool is_look = m_actions[action].kind == ActionKind::Look;
                const f32  factor  = is_look ? STICK_ANGLE * elapsed * m_options.stick_sensitivity : 1.0f;
                m_states[action].value += apply_slot(slot, value) * factor;
            });
        }

        for (u8 trigger = 0; trigger < 2; ++trigger) {
            const Control control{ControlType::GamepadTrigger, trigger};
            const f32     raw =
                m_gamepads[m_gamepad].values[static_cast<usize>(platform::GamepadAxis::LeftTrigger) + trigger];
            for_each_match(control, resolve(control), [&](u32 action, const SlotDesc& slot, Run&) {
                if (m_actions[action].kind == ActionKind::Axis && slot.direction == Direction::None) {
                    const Vec2 value = apply_dead_zone({0.0f, raw}, std::max(slot.dead_zone, 0.0f));
                    m_states[action].value.x += apply_slot(slot, value).y;
                }
            });
        }
    }

    /** @brief Add the directions of keys to the axes. */
    void InputSystem::update_keys() noexcept {
        for (u32 i = 0; i < BUTTON_COUNT; ++i) {
            ButtonState& button = m_buttons[i];
            if (!button.is_down && !button.is_touched) {
                continue;
            }

            for_each_match(get_control(i), button.owner, [&](u32 action, const SlotDesc& slot, Run&) {
                if (slot.direction != Direction::None) {
                    const Vec2 value = apply_slot(slot, get_vector(slot.direction));
                    m_states[action].value += m_actions[action].kind == ActionKind::Axis ? Vec2(value.y, 0.0f) : value;
                }
            });
            button.is_touched = false;
        }
    }

    void InputSystem::update_states(platform::TimePoint now) noexcept {
        for (u32 i = 0; i < m_actions.size(); ++i) {
            ActionInfo&  action = m_actions[i];
            ActionState& state  = m_states[i];
            switch (action.kind) {
                case ActionKind::Button: {
                    const bool was_active = state.is_active;
                    const bool is_toggle  = action.mode == ButtonMode::Toggle;
                    // A press shorter than a frame lasts until the next update.
                    state.is_active   = is_toggle ? action.is_on : action.active_count || action.is_fired;
                    state.is_pressed  = action.is_fired;
                    state.is_released = was_active && !state.is_active;
                    state.held_time   = 0.0f;
                    if (state.is_active) {
                        state.held_time = static_cast<f32>(std::max(get_seconds(action.fire_time, now), 0.0));
                        state.value.x   = 1.0f;
                    }
                    break;
                }
                case ActionKind::Axis:
                    state.value.x = std::clamp(state.value.x, -1.0f, 1.0f) + action.movement.y;
                    break;
                case ActionKind::Axis2D:
                    state.value = limit_length(state.value);
                    break;
                case ActionKind::Look:
                    state.value += action.movement * (MOUSE_ANGLE * m_options.mouse_sensitivity);
                    if (m_options.invert_look) {
                        state.value.y = -state.value.y;
                    }
                    break;
            }

            action.is_fired = false;
            action.movement = {};
        }
    }

    // Access

    const ActionState& InputSystem::get_button(StringId action) const noexcept {
        const ActionState& state = m_states[get_action(action)];
        WG_VERIFY(state.kind == ActionKind::Button, "The action is not a button");
        return state;
    }

    Vec2 InputSystem::get_value(StringId action, ActionKind kind) const noexcept {
        const ActionState& state = m_states[get_action(action)];
        WG_VERIFY(state.kind == kind, "The action has another kind");
        return state.value;
    }

    u32 InputSystem::get_action(StringId name) const noexcept {
        const auto found = std::ranges::find(m_states, name, &ActionState::name);
        WG_VERIFY(found != m_states.end(), "The action does not exist");
        return static_cast<u32>(found - m_states.begin());
    }

    u32 InputSystem::get_set(StringId name) const noexcept {
        const auto found = std::ranges::find(m_sets, name, &SetInfo::name);
        WG_VERIFY(found != m_sets.end(), "The action set does not exist");
        return static_cast<u32>(found - m_sets.begin());
    }

    void InputSystem::reset_toggle(StringId action) noexcept {
        m_actions[get_action(action)].is_on = false;
    }

    Span<SlotDesc> InputSystem::get_slots(u32 layout, u32 action) noexcept {
        const usize first = (layout * m_actions.size() + action) * MAX_SLOTS_PER_ACTION;
        return m_slots.as_span().subspan(first, MAX_SLOTS_PER_ACTION);
    }

    Span<const SlotDesc> InputSystem::get_slots(u32 layout, u32 action) const noexcept {
        const usize first = (layout * m_actions.size() + action) * MAX_SLOTS_PER_ACTION;
        return m_slots.as_span().subspan(first, MAX_SLOTS_PER_ACTION);
    }

    Span<const SlotDesc> InputSystem::get_active_slots(DeviceKind device, u32 action) const noexcept {
        const u32 layout = m_active_layouts[static_cast<usize>(device)];
        return layout == NONE ? Span<const SlotDesc>() : get_slots(layout, action);
    }

    InputSystem::Run& InputSystem::get_run(DeviceKind device, u32 action, u32 slot) noexcept {
        return m_runs[(static_cast<usize>(device) * m_actions.size() + action) * MAX_SLOTS_PER_ACTION + slot];
    }

} // namespace wmoge::input
