// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/input/input_files.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/serialization/cooked_file.hpp>

#include <algorithm>
#include <memory>

namespace wmoge::input {

    namespace {

        [[nodiscard]] StringView to_view(const schema::CookedString& text) noexcept {
            const Span<const char> characters = text.view();
            return {characters.data(), characters.size()};
        }

        /** @brief Names appear in the file of the player, so they need no escapes there. */
        [[nodiscard]] bool is_valid_name(StringView name) noexcept {
            return !name.empty() && name.size() <= 63 && std::ranges::all_of(name, [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            });
        }

        /** @brief Finds the problems of one set of files. */
        class Checker {
        public:
            Checker(const InputFiles& files, InputProblemSink& sink) noexcept
                : m_files(files),
                  m_sink(sink) {}

            [[nodiscard]] bool check() {
                check_names();
                for (const LayoutDesc& layout : m_files.layouts) {
                    check_layout(layout);
                }

                return m_is_valid;
            }

        private:
            struct ActionInfo {
                const ActionSetDesc* set    = nullptr;
                const ActionDesc*    action = nullptr;
            };

            template<typename... Args>
            void error(FormatString<Args...> pattern, Args&&... args) {
                m_is_valid = false;
                m_sink.report(true, format<TEXT_SIZE>(pattern, std::forward<Args>(args)...));
            }

            void check_names() {
                usize action_count = 0;
                for (usize i = 0; i < m_files.sets.size(); ++i) {
                    const ActionSetDesc& set = m_files.sets[i];
                    action_count += set.actions.size();
                    if (!is_valid_name(set.name)) {
                        error("'{}' is not a valid name of a set", set.name);
                    }

                    if (contains(m_files.sets.first(i), set.name)) {
                        error("The set '{}' exists twice", set.name);
                    }

                    for (usize j = 0; j < set.actions.size(); ++j) {
                        const StringView name = set.actions[j].name;
                        if (!is_valid_name(name)) {
                            error("'{}' is not a valid name of an action in '{}'", name, set.name);
                        }

                        if (contains(set.actions.first(j), name)) {
                            error("The action '{}.{}' exists twice", set.name, name);
                        }
                    }
                }

                for (usize i = 0; i < m_files.layouts.size(); ++i) {
                    const StringView name = m_files.layouts[i].name;
                    if (!is_valid_name(name)) {
                        error("'{}' is not a valid name of a layout", name);
                    }

                    if (contains(m_files.layouts.first(i), name)) {
                        error("The layout '{}' exists twice", name);
                    }
                }

                if (m_files.sets.size() > MAX_ACTION_SETS || action_count > MAX_ACTIONS) {
                    error("There are more than {} sets or {} actions", MAX_ACTION_SETS, MAX_ACTIONS);
                }
            }

            void check_layout(const LayoutDesc& layout) {
                for (usize i = 0; i < layout.bindings.size(); ++i) {
                    const LayoutBindingDesc& item = layout.bindings[i];
                    const ActionInfo         info = find_action(item.action);
                    if (!info.action) {
                        error("The layout '{}' uses an unknown action", layout.name);
                        continue;
                    }

                    if (!is_usable(item.slot, info.action->kind, layout.device)) {
                        const auto text = to_text(item.slot.binding);
                        error(
                            "{}: '{}.{}' cannot use '{}' in this way",
                            layout.name,
                            info.set->name,
                            info.action->name,
                            text.view()
                        );
                    }

                    check_slots(layout, i, info);
                    for (const LayoutBindingDesc& other : layout.bindings.first(i)) {
                        const ActionInfo other_info = find_action(other.action);
                        if (other_info.set == info.set) {
                            check_conflict(layout, item, info, other, other_info);
                        }
                    }
                }
            }

            /** @brief An action has up to two keys, one key per direction or several keys for a double tap. */
            void check_slots(const LayoutDesc& layout, usize index, const ActionInfo& info) {
                const LayoutBindingDesc& item       = layout.bindings[index];
                usize                    count      = 1;
                bool                     is_correct = true;
                for (const LayoutBindingDesc& other : layout.bindings.first(index)) {
                    if (other.action == item.action) {
                        ++count;
                        const Direction direction = item.slot.direction;
                        is_correct = is_correct
                                     && (other.slot.direction == Direction::None) == (direction == Direction::None)
                                     && (direction == Direction::None || other.slot.direction != direction);
                    }
                }

                const bool can_have_four =
                    item.slot.direction != Direction::None || item.slot.trigger == Trigger::DoubleTap;
                if (!is_correct || count > (can_have_four ? MAX_SLOTS_PER_ACTION : 2)) {
                    error("{}: '{}.{}' has too many bindings", layout.name, info.set->name, info.action->name);
                }
            }

            void check_conflict(
                const LayoutDesc&        layout,
                const LayoutBindingDesc& item,
                const ActionInfo&        info,
                const LayoutBindingDesc& other,
                const ActionInfo&        other_info
            ) {
                if (!item.slot.binding.overlaps(other.slot.binding)
                    || !interfere(item.slot.trigger, other.slot.trigger)) {
                    return;
                }

                const bool is_error = item.slot.trigger == other.slot.trigger;
                m_is_valid          = m_is_valid && !is_error;
                m_sink.report(
                    is_error,
                    format<TEXT_SIZE>(
                        "{}: '{}' fires both '{}.{}' and '{}.{}'",
                        layout.name,
                        to_text(item.slot.binding).view(),
                        info.set->name,
                        other_info.action->name,
                        info.set->name,
                        info.action->name
                    )
                );
            }

            [[nodiscard]] ActionInfo find_action(u32 index) const noexcept {
                for (const ActionSetDesc& set : m_files.sets) {
                    if (index < set.actions.size()) {
                        return {&set, &set.actions[index]};
                    }

                    index -= static_cast<u32>(set.actions.size());
                }

                return {};
            }

            template<typename T>
            [[nodiscard]] static bool contains(Span<const T> items, StringView name) noexcept {
                return std::ranges::any_of(items, [&](const T& item) { return item.name == name; });
            }

        private:
            static constexpr usize TEXT_SIZE = 511;

            const InputFiles& m_files;
            InputProblemSink& m_sink;
            bool              m_is_valid = true;
        };

    } // namespace

    bool is_usable(const SlotDesc& slot, ActionKind kind, DeviceKind device) noexcept {
        const Control control  = slot.binding.control;
        const auto    is_known = [&](Control item) {
            return !get_control_name(item).empty() && item.get_device() == device;
        };
        if (!is_known(control)) {
            return false;
        }

        for (const Control held : slot.binding.held) {
            const bool is_free = held.type == ControlType::None;
            if (!is_free && (!is_known(held) || !held.is_digital() || held.overlaps(control))) {
                return false;
            }
        }

        if (slot.binding.held[0].type != ControlType::None && slot.binding.held[0].overlaps(slot.binding.held[1])) {
            return false;
        }

        if (kind == ActionKind::Button) {
            return control.is_digital() && slot.direction == Direction::None;
        }

        if (slot.trigger != Trigger::Press) {
            return false;
        }

        const bool is_vertical = slot.direction == Direction::Up || slot.direction == Direction::Down;
        const bool is_stick    = control.type == ControlType::GamepadStick;
        switch (kind) {
            case ActionKind::Axis:
                return slot.direction == Direction::None
                           ? control.type == ControlType::MouseWheel || control.type == ControlType::GamepadTrigger
                           : is_vertical && control.is_digital();
            case ActionKind::Axis2D:
                return slot.direction == Direction::None ? is_stick : control.is_digital();
            default:
                return slot.direction == Direction::None && (is_stick || control.type == ControlType::MouseMotion);
        }
    }

    bool check_input_files(const InputFiles& files, InputProblemSink& sink) {
        return Checker(files, sink).check();
    }

    struct CookedInputLoader::State {
        explicit State(Allocator& memory) noexcept
            : allocator(memory),
              actions(memory),
              sets(memory),
              bindings(memory),
              layouts(memory) {}

        ~State() { allocator.deallocate(file); }

        Allocator&               allocator;
        void*                    file = nullptr;
        Array<ActionDesc>        actions;
        Array<ActionSetDesc>     sets;
        Array<LayoutBindingDesc> bindings;
        Array<LayoutDesc>        layouts;
    };

    CookedInputLoader::CookedInputLoader() noexcept = default;

    CookedInputLoader::~CookedInputLoader() {
        release();
    }

    Result<InputFiles> CookedInputLoader::load(io::FileSystem& files, Allocator& allocator) {
        release();
        m_state = std::construct_at(
            static_cast<State*>(allocator.allocate(sizeof(State), alignof(State), WG_ALLOC_META("input files"))),
            allocator
        );
        InputFiles   result;
        const Status status = read(files, result);
        if (!status) {
            WG_LOG_ERROR(LOG_INPUT, "Cannot read '{}': {}", PATH, status);
            release();
            return status;
        }

        return result;
    }

    void CookedInputLoader::release() {
        if (m_state) {
            Allocator& allocator = m_state->allocator;
            std::destroy_at(m_state);
            allocator.deallocate(m_state);
            m_state = nullptr;
        }
    }

    Status CookedInputLoader::read(io::FileSystem& files, InputFiles& out_files) {
        const Result<io::FileHandle> file = files.open(PATH);
        WG_TRY(file.status());
        const auto size   = static_cast<usize>(files.get_size(file.value()));
        Status     status = StatusCode::CorruptData;
        if (size) {
            constexpr usize ALIGNMENT = serialization::COOKED_FILE_ALIGNMENT;
            m_state->file             = m_state->allocator.try_allocate(size, ALIGNMENT, WG_ALLOC_META("input files"));
            status                    = StatusCode::OutOfMemory;
            if (m_state->file) {
                status = files.read(file.value(), 0, Span<byte>(static_cast<byte*>(m_state->file), size));
            }
        }

        files.close(file.value());
        WG_TRY(status);
        const Result<Span<byte>> block =
            serialization::open_cooked_file(Span<byte>(static_cast<byte*>(m_state->file), size));
        WG_TRY(block.status());
        const Result<const InputData*> data = schema::open_block<InputData>(block.value());
        WG_TRY(data.status());

        // The arrays must not grow later, because descriptions refer to them.
        const Span<const ActionSet> sets          = data.value()->sets.view();
        const Span<const Layout>    layouts       = data.value()->layouts.view();
        usize                       action_count  = 0;
        usize                       binding_count = 0;
        for (const ActionSet& set : sets) {
            action_count += set.actions.view().size();
        }

        for (const Layout& layout : layouts) {
            binding_count += layout.bindings.view().size();
        }

        const AllocationMeta meta = WG_ALLOC_META("input files");
        WG_TRY(m_state->actions.try_reserve(action_count, meta));
        WG_TRY(m_state->sets.try_reserve(sets.size(), meta));
        WG_TRY(m_state->bindings.try_reserve(binding_count, meta));
        WG_TRY(m_state->layouts.try_reserve(layouts.size(), meta));

        for (const ActionSet& set : sets) {
            const usize first = m_state->actions.size();
            for (const Action& action : set.actions.view()) {
                m_state->actions.push_back(
                    {.name = to_view(action.name), .kind = action.kind, .mode = action.mode, .is_locked = action.locked}
                );
            }

            ActionSetDesc desc{
                .name            = to_view(set.name),
                .is_pass_through = set.pass_through,
                .actions         = m_state->actions.as_span().subspan(first),
            };
            if (set.cursor.present) {
                desc.cursor = static_cast<platform::CursorMode>(set.cursor.value);
            }

            m_state->sets.push_back(desc);
        }

        for (const Layout& layout : layouts) {
            const usize first = m_state->bindings.size();
            for (const LayoutBinding& binding : layout.bindings.view()) {
                m_state->bindings.push_back({
                    .action = binding.action,
                    .slot   = {
                        .binding   = {unpack(binding.control), {unpack(binding.held[0]), unpack(binding.held[1])}},
                        .trigger   = binding.trigger,
                        .direction = binding.direction,
                        .invert    = binding.invert,
                        .scale     = binding.scale,
                        .dead_zone = binding.dead_zone,
                    },
                });
            }

            m_state->layouts.push_back({
                .name     = to_view(layout.name),
                .device   = layout.device,
                .bindings = m_state->bindings.as_span().subspan(first),
            });
        }

        out_files.sets    = m_state->sets.as_span();
        out_files.layouts = m_state->layouts.as_span();
        return StatusCode::Ok;
    }

} // namespace wmoge::input
