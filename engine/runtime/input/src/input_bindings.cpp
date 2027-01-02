// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/config/line_reader.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/input/input_system.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/window_system.hpp>

#include <algorithm>
#include <cstring>

namespace wmoge::input {

    namespace {

        constexpr usize MAX_NAME_SIZE = 127; ///< Of `set.action`.

        class LogProblemSink final : public InputProblemSink {
        public:
            void report([[maybe_unused]] bool is_error, [[maybe_unused]] StringView text) override {
                if (is_error) {
                    WG_LOG_ERROR(LOG_INPUT, "{}", text);
                } else {
                    WG_LOG_WARNING(LOG_INPUT, "{}", text);
                }
            }
        };

        [[nodiscard]] Control remove_side(Control control) noexcept {
            for (u8 i = 0; i < static_cast<u8>(ModifierKey::Count); ++i) {
                const Control modifier = Control::modifier(static_cast<ModifierKey>(i));
                if (control.overlaps(modifier)) {
                    return modifier;
                }
            }

            return control;
        }

    } // namespace

    InputSystem::InputSystem(
        Allocator&              allocator,
        io::FileSystem&         files,
        io::AsyncIo&            async_io,
        const config::Settings& settings
    ) noexcept
        : m_allocator(allocator),
          m_files(files),
          m_settings(settings),
          m_player_file(async_io, allocator),
          m_text(allocator),
          m_sets(allocator),
          m_actions(allocator),
          m_states(allocator),
          m_layouts(allocator),
          m_slots(allocator),
          m_default_slots(allocator),
          m_runs(allocator),
          m_stack(allocator) {}

    Status InputSystem::initialize(const InputSystemDesc& desc) noexcept {
        if (!desc.loader) {
            return StatusCode::InvalidArgument;
        }

        m_desc                          = desc;
        const Result<InputFiles> files  = desc.loader->load(m_files, m_allocator);
        Status                   status = files.status();
        if (files) {
            LogProblemSink sink;
            const bool     is_valid = check_input_files(files.value(), sink) && !files.value().has_errors;
            status                  = is_valid ? create(files.value()) : Status(StatusCode::InvalidArgument);
        }

        desc.loader->release();
        m_desc.loader = nullptr;
        WG_TRY(status);

        if (!desc.player_file.empty()) {
            read_player_file();
            WG_TRY(m_player_file.initialize({
                .path     = desc.player_file,
                .max_size = get_max_player_file_size(),
                .owner    = this,
                .format   = [](const void* owner, Span<char> buffer) noexcept {
                    return static_cast<const InputSystem*>(owner)->format_player_file(buffer);
                },
            }));
        }

        m_desc.player_file = {};
        apply_settings(m_settings.get<InputSettings>());
        return StatusCode::Ok;
    }

    Status InputSystem::create(const InputFiles& files) noexcept {
        usize text_size    = 0;
        usize action_count = 0;
        for (const ActionSetDesc& set : files.sets) {
            text_size += set.name.size();
            action_count += set.actions.size();
            for (const ActionDesc& action : set.actions) {
                text_size += action.name.size();
            }
        }

        for (const LayoutDesc& layout : files.layouts) {
            text_size += layout.name.size();
        }

        const AllocationMeta meta       = WG_ALLOC_META("input");
        const usize          slot_count = action_count * MAX_SLOTS_PER_ACTION;
        WG_TRY(m_text.try_reserve(text_size, meta));
        WG_TRY(m_sets.try_reserve(files.sets.size(), meta));
        WG_TRY(m_actions.try_reserve(action_count, meta));
        WG_TRY(m_states.try_reserve(action_count, meta));
        WG_TRY(m_layouts.try_reserve(files.layouts.size(), meta));
        WG_TRY(m_slots.try_reserve(files.layouts.size() * slot_count, meta));
        WG_TRY(m_default_slots.try_reserve(files.layouts.size() * slot_count, meta));
        WG_TRY(m_runs.try_reserve(DEVICE_COUNT * slot_count, meta));
        WG_TRY(m_stack.try_reserve(files.sets.size(), meta));

        const auto copy = [&](StringView text) {
            const usize first = m_text.size();
            m_text.append(Span<const char>(text.data(), text.size()));
            return StringView(m_text.data() + first, text.size());
        };
        for (const ActionSetDesc& set : files.sets) {
            const auto index = static_cast<u32>(m_sets.size());
            m_sets.push_back({
                .text            = copy(set.name),
                .name            = StringId::from_string(set.name),
                .cursor          = set.cursor,
                .is_pass_through = set.is_pass_through,
                .first           = static_cast<u32>(m_actions.size()),
                .count           = static_cast<u32>(set.actions.size()),
            });
            for (const ActionDesc& action : set.actions) {
                const auto  name = format<MAX_NAME_SIZE>("{}.{}", set.name, action.name);
                ActionInfo& info = m_actions.emplace_back();
                info.text        = copy(action.name);
                info.set         = index;
                info.kind        = action.kind;
                info.mode        = action.mode;
                info.is_locked   = action.is_locked;

                info.default_mode = action.mode;
                m_states.push_back({.name = StringId::from_string(name), .kind = action.kind, .value = {}});
            }
        }

        m_runs.resize(DEVICE_COUNT * slot_count);
        m_slots.resize(files.layouts.size() * slot_count);
        for (const LayoutDesc& layout : files.layouts) {
            const auto index = static_cast<u32>(m_layouts.size());
            m_layouts.push_back(
                {.text = copy(layout.name), .name = StringId::from_string(layout.name), .device = layout.device}
            );
            for (const LayoutBindingDesc& binding : layout.bindings) {
                const Span<SlotDesc> slots     = get_slots(index, binding.action);
                const Direction      direction = binding.slot.direction;
                usize                slot      = 0;
                if (direction != Direction::None) {
                    slot = static_cast<usize>(direction) - 1;
                } else {
                    while (!slots[slot].binding.empty()) {
                        ++slot;
                    }
                }

                slots[slot] = binding.slot;
            }

            // Keys that the player adds later behave like the existing ones.
            for (u32 action = 0; action < action_count; ++action) {
                const Span<SlotDesc> slots = get_slots(index, action);
                const auto           used =
                    std::ranges::find_if(slots, [](const SlotDesc& slot) { return !slot.binding.empty(); });
                for (usize i = 0; used != slots.end() && i < slots.size(); ++i) {
                    if (slots[i].binding.empty()) {
                        slots[i]         = *used;
                        slots[i].binding = {};
                        slots[i].direction =
                            used->direction == Direction::None ? Direction::None : static_cast<Direction>(i + 1);
                    }
                }
            }
        }

        m_default_slots.append(m_slots.as_span());
        return StatusCode::Ok;
    }

    void InputSystem::apply_settings(const InputSettings& settings) noexcept {
        const InputSettings defaults;
        const u32           layouts[DEVICE_COUNT] = {
            choose_layout(settings.keyboard_layout, defaults.keyboard_layout, DeviceKind::KeyboardMouse),
            choose_layout(settings.gamepad_layout, defaults.gamepad_layout, DeviceKind::Gamepad),
        };
        m_options = settings;
        if (!std::ranges::equal(layouts, m_active_layouts)) {
            release_all();
            std::ranges::copy(layouts, m_active_layouts);
        }
    }

    u32 InputSystem::choose_layout(StringView name, StringView default_name, DeviceKind device) const noexcept {
        const auto find = [&](StringView text) {
            const u32 layout = find_layout(StringId::from_string(text));
            return layout != NONE && m_layouts[layout].device == device ? layout : NONE;
        };
        if (const u32 layout = find(name); layout != NONE) {
            return layout;
        }

        u32 layout = find(default_name);
        for (u32 i = 0; layout == NONE && i < m_layouts.size(); ++i) {
            layout = m_layouts[i].device == device ? i : NONE;
        }

        if (layout != NONE) {
            WG_LOG_WARNING(LOG_INPUT, "Unknown layout '{}', using '{}'", name, m_layouts[layout].text);
        }

        return layout;
    }

    u32 InputSystem::find_layout(StringId name) const noexcept {
        const auto found = std::ranges::find(m_layouts, name, &LayoutInfo::name);
        return found == m_layouts.end() ? NONE : static_cast<u32>(found - m_layouts.begin());
    }

    // Changes of the player

    void InputSystem::read_player_file() noexcept {
        if (!m_files.get_info(m_desc.player_file)) {
            return;
        }

        Array<char>  text(m_allocator);
        const Status status = [&]() -> Status {
            const Result<io::FileHandle> file = m_files.open(m_desc.player_file);
            WG_TRY(file.status());
            const u64 size        = m_files.get_size(file.value());
            Status    read_status = StatusCode::OutOfCapacity;
            if (size <= config::MAX_SETTINGS_FILE_SIZE) {
                read_status = text.try_reserve(static_cast<usize>(size), WG_ALLOC_META("player bindings"));
            }

            if (read_status && size) {
                text.resize(static_cast<usize>(size));
                read_status = m_files.read(file.value(), 0, std::as_writable_bytes(text.as_span()));
            }

            m_files.close(file.value());
            return read_status;
        }();
        if (!status) {
            WG_LOG_WARNING(LOG_INPUT, "Cannot read '{}': {}", m_desc.player_file, status);
            return;
        }

        config::LineReader reader(StringView(text.data(), text.size()));
        for (config::Line line; reader.read(line);) {
            apply_line(line);
        }

#if WG_ENABLE_NON_RETAIL
        // New defaults can use a key that the player chose earlier for something else.
        for (u32 layout = 0; layout < m_layouts.size(); ++layout) {
            for (u32 action = 0; action < m_actions.size(); ++action) {
                const Span<const SlotDesc> slots = get_slots(layout, action);
                for (u32 slot = 0; slot < slots.size(); ++slot) {
                    const Binding&      binding  = slots[slot].binding;
                    const CaptureResult conflict = find_conflict(layout, action, slot, binding);
                    if (conflict.conflict && get_action(conflict.conflict) > action) {
                        const ActionInfo& other = m_actions[get_action(conflict.conflict)];
                        const auto        keys  = to_text(binding);
                        WG_LOG_WARNING(
                            LOG_INPUT,
                            "{}: '{}' fires both '{}' and '{}' of '{}'",
                            m_layouts[layout].text,
                            keys.view(),
                            m_actions[action].text,
                            other.text,
                            m_sets[other.set].text
                        );
                    }
                }
            }
        }
#endif
    }

    void InputSystem::apply_line(const config::Line& line) noexcept {
        const auto warn = [&]([[maybe_unused]] StringView text) {
            WG_LOG_WARNING(LOG_INPUT, "{}:{}: {} '{}'", m_desc.player_file, line.number, text, line.name);
        };
        const usize first = line.name.find('.');
        const usize last  = line.name.rfind('.');
        if (!line.has_value || first == StringView::npos || first == last) {
            warn("expected layout.set.action = keys instead of");
            return;
        }

        const auto find_action = [&](StringView name) {
            const auto found = std::ranges::find(m_states, StringId::from_string(name), &ActionState::name);
            return found == m_states.end() ? NONE : static_cast<u32>(found - m_states.begin());
        };
        const u32 layout = find_layout(StringId::from_string(line.name.substr(0, first)));
        if (const u32 action = find_action(line.name.substr(first + 1)); layout != NONE && action != NONE) {
            if (m_actions[action].is_locked) {
                warn("the keys are fixed for");
            } else if (!apply_bindings(layout, action, line.value)) {
                warn("invalid keys for");
            }

            return;
        }

        const u32  action    = find_action(line.name.substr(0, last));
        const bool is_toggle = line.value == "Toggle";
        if (action == NONE || line.name.substr(last + 1) != "mode") {
            warn("unknown action");
        } else if (m_actions[action].kind != ActionKind::Button || (!is_toggle && line.value != "Hold")) {
            warn("invalid value for");
        } else {
            m_actions[action].mode = is_toggle ? ButtonMode::Toggle : ButtonMode::Hold;
        }
    }

    /** @brief Take over a list such as `F, Shift+R`. An empty item removes the key of a slot. */
    bool InputSystem::apply_bindings(u32 layout, u32 action, StringView value) noexcept {
        Binding bindings[MAX_SLOTS_PER_ACTION];
        for (u32 slot = 0; !value.empty(); ++slot) {
            const usize      end  = std::min(value.find(','), value.size());
            const StringView text = config::trim(value.substr(0, end));
            value.remove_prefix(std::min(end + 1, value.size()));
            if (text.empty()) {
                continue;
            }

            const Optional<Binding> binding = parse_binding(text, m_layouts[layout].device);
            if (!binding || !can_bind(layout, action, slot, *binding)) {
                return false;
            }

            bindings[slot] = *binding;
        }

        const Span<SlotDesc> slots = get_slots(layout, action);
        for (u32 slot = 0; slot < slots.size(); ++slot) {
            slots[slot].binding = bindings[slot];
        }

        return true;
    }

    usize InputSystem::get_max_player_file_size() const noexcept {
        constexpr usize MAX_KEYS_SIZE = MAX_SLOTS_PER_ACTION * (Binding::MAX_TEXT_SIZE + 2);
        usize           size          = 0;
        for (const ActionInfo& action : m_actions) {
            const usize name_size = m_sets[action.set].text.size() + action.text.size();
            size += name_size + StringView("..mode = Toggle\n").size();
            for (const LayoutInfo& layout : m_layouts) {
                size += layout.text.size() + name_size + StringView(".. = \n").size() + MAX_KEYS_SIZE;
            }
        }

        return size;
    }

    StringView InputSystem::format_player_file(Span<char> buffer) const noexcept {
        usize      size   = 0;
        const auto append = [&](StringView text) {
            WG_VERIFY(text.size() <= buffer.size() - size);
            std::memcpy(buffer.data() + size, text.data(), text.size());
            size += text.size();
        };
        const auto append_name = [&](const ActionInfo& action) {
            append(m_sets[action.set].text);
            append(".");
            append(action.text);
        };
        for (u32 layout = 0; layout < m_layouts.size(); ++layout) {
            for (u32 action = 0; action < m_actions.size(); ++action) {
                const Span<const SlotDesc> slots    = get_slots(layout, action);
                const SlotDesc* const      defaults = m_default_slots.data() + (slots.data() - m_slots.data());
                usize                      count    = 0;
                bool                       is_same  = true;
                for (usize i = 0; i < slots.size(); ++i) {
                    count   = slots[i].binding.empty() ? count : i + 1;
                    is_same = is_same && slots[i].binding == defaults[i].binding;
                }

                if (is_same) {
                    continue;
                }

                append(m_layouts[layout].text);
                append(".");
                append_name(m_actions[action]);
                append(" = ");
                for (usize i = 0; i < count; ++i) {
                    append(i ? ", " : "");
                    append(to_text(slots[i].binding));
                }

                append("\n");
            }
        }

        for (const ActionInfo& action : m_actions) {
            if (action.mode != action.default_mode) {
                append_name(action);
                append(action.mode == ButtonMode::Toggle ? ".mode = Toggle\n" : ".mode = Hold\n");
            }
        }

        return {buffer.data(), size};
    }

    bool InputSystem::can_bind(u32 layout, u32 action, u32 slot, const Binding& binding) const noexcept {
        if (slot >= MAX_SLOTS_PER_ACTION) {
            return false;
        }

        SlotDesc desc = m_default_slots[(layout * m_actions.size() + action) * MAX_SLOTS_PER_ACTION + slot];
        if (slot >= 2 && desc.binding.empty() && desc.direction == Direction::None) {
            return false;
        }

        desc.binding = binding;
        return is_usable(desc, m_actions[action].kind, m_layouts[layout].device);
    }

    /** @brief Find another key of the same set that would fire together with this one. */
    CaptureResult InputSystem::find_conflict(u32 layout, u32 action, u32 slot, const Binding& binding) const noexcept {
        CaptureResult  result{.binding = binding, .conflict = {}};
        const SetInfo& set     = m_sets[m_actions[action].set];
        const Trigger  trigger = get_slots(layout, action)[slot].trigger;
        for (u32 other = set.first; !binding.empty() && other < set.first + set.count; ++other) {
            const Span<const SlotDesc> slots = get_slots(layout, other);
            for (u32 i = 0; i < slots.size(); ++i) {
                const SlotDesc& candidate = slots[i];
                if ((other != action || i != slot) && !candidate.binding.empty() && candidate.binding.overlaps(binding)
                    && interfere(candidate.trigger, trigger)) {
                    result.conflict      = m_states[other].name;
                    result.conflict_slot = i;
                    return result;
                }
            }
        }

        return result;
    }

    Binding InputSystem::get_binding(StringId action, u32 slot, DeviceKind device) const noexcept {
        const Span<const SlotDesc> slots = get_active_slots(device, get_action(action));
        return slot < slots.size() ? slots[slot].binding : Binding();
    }

    Result<StringView> InputSystem::get_display_name(Control control, Span<char> buffer) const noexcept {
        if (control.type == ControlType::Key && m_desc.window_system) {
            return m_desc.window_system->get_key_name(static_cast<platform::Key>(control.code), buffer);
        }

        return try_format_to(buffer, "{}", get_control_name(control));
    }

    Status InputSystem::set_binding(StringId action, u32 slot, const Binding& binding, ConflictRule rule) noexcept {
        const u32 index  = get_action(action);
        const u32 layout = m_active_layouts[static_cast<usize>(binding.control.get_device())];
        if (m_actions[index].is_locked) {
            return StatusCode::AccessDenied;
        }

        if (layout == NONE || !can_bind(layout, index, slot, binding)) {
            return StatusCode::InvalidArgument;
        }

        // Change a copy of the action set first, so failures leave everything as it was.
        const Binding previous = get_slots(layout, index)[slot].binding;
        const auto    fail     = [&](u32 count, const CaptureResult* conflicts, StatusCode code) {
            for (u32 i = 0; i < count; ++i) {
                get_slots(layout, get_action(conflicts[i].conflict))[conflicts[i].conflict_slot].binding =
                    conflicts[i].binding;
            }

            return Status(code);
        };
        CaptureResult conflicts[MAX_SLOTS_PER_ACTION];
        for (u32 count = 0;; ++count) {
            const CaptureResult conflict = find_conflict(layout, index, slot, binding);
            if (!conflict.conflict) {
                break;
            }

            const u32 other = get_action(conflict.conflict);
            Binding&  key   = get_slots(layout, other)[conflict.conflict_slot].binding;
            if (m_actions[other].is_locked) {
                return fail(count, conflicts, StatusCode::AccessDenied);
            }

            const bool is_swap = rule == ConflictRule::Swap && !count;
            const bool can_swap =
                !is_swap || previous.empty() || can_bind(layout, other, conflict.conflict_slot, previous);
            if (rule == ConflictRule::Fail || count == std::size(conflicts) || !can_swap) {
                return fail(count, conflicts, StatusCode::InvalidArgument);
            }

            conflicts[count]         = conflict;
            conflicts[count].binding = key;
            key                      = is_swap ? previous : Binding();
        }

        get_slots(layout, index)[slot].binding = binding;
        reset_input();
        return StatusCode::Ok;
    }

    void InputSystem::reset_bindings(StringId layout) noexcept {
        const u32 index = find_layout(layout);
        WG_VERIFY(index != NONE, "The layout does not exist");
        const usize count = m_actions.size() * MAX_SLOTS_PER_ACTION;
        std::ranges::copy(m_default_slots.as_span().subspan(index * count, count), m_slots.data() + index * count);
        reset_input();
    }

    void InputSystem::set_button_mode(StringId action, ButtonMode mode) noexcept {
        const u32 index = get_action(action);
        WG_VERIFY(m_actions[index].kind == ActionKind::Button, "The action is not a button");
        reset_action(index);
        m_actions[index].mode = mode;
    }

    ButtonMode InputSystem::get_button_mode(StringId action) const noexcept {
        return m_actions[get_action(action)].mode;
    }

    // Capture

    Status InputSystem::begin_capture(StringId action, u32 slot, DeviceKind device) noexcept {
        const u32 index  = get_action(action);
        const u32 layout = m_active_layouts[static_cast<usize>(device)];
        if (m_actions[index].is_locked) {
            return StatusCode::AccessDenied;
        }

        const Control key = device == DeviceKind::Gamepad ? Control::gamepad_button(platform::GamepadButton::A)
                                                          : Control::key(platform::Key::A);
        if (layout == NONE || !can_bind(layout, index, slot, {key, {}})) {
            return StatusCode::InvalidArgument;
        }

        reset_input();
        m_next_capture_result.reset();
        m_capture            = {};
        m_capture.is_running = true;
        m_capture.action     = index;
        m_capture.slot       = slot;
        m_capture.device     = device;
        return StatusCode::Ok;
    }

    void InputSystem::capture_press(Control control) noexcept {
        if (control == Control::key(platform::Key::Escape)) {
            m_capture.is_running = false;
        } else if (control.get_device() == m_capture.device && m_capture.count < std::size(m_capture.pressed)) {
            m_capture.pressed[m_capture.count++] = control;
        }
    }

    void InputSystem::capture_release(Control control) noexcept {
        const Span<const Control> pressed(m_capture.pressed, m_capture.count);
        if (std::ranges::find(pressed, control) == pressed.end()) {
            return; // It was already held when the capture began.
        }

        Binding binding{.control = pressed.back(), .held = {}};
        for (usize i = 0; i + 1 < pressed.size(); ++i) {
            binding.held[i] = remove_side(pressed[i]);
        }

        m_capture.count  = 0;
        const u32 layout = m_active_layouts[static_cast<usize>(m_capture.device)];
        if (can_bind(layout, m_capture.action, m_capture.slot, binding)) {
            m_capture.is_running  = false;
            m_next_capture_result = find_conflict(layout, m_capture.action, m_capture.slot, binding);
        }
    }

} // namespace wmoge::input
