// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/input/control.hpp>
#include <wmoge/input/input_files.generated.hpp>
#include <wmoge/platform/window.hpp>

namespace wmoge::io {
    class FileSystem;
} // namespace wmoge::io

namespace wmoge::input {

    inline constexpr usize MAX_ACTION_SETS      = 16;
    inline constexpr usize MAX_ACTIONS          = 256;
    inline constexpr usize MAX_SLOTS_PER_ACTION = 4; ///< One per direction. Other actions have up to two.

    struct ActionDesc {
        StringView name;
        ActionKind kind      = ActionKind::Button;
        ButtonMode mode      = ButtonMode::Hold;
        bool       is_locked = false; ///< Players cannot change its keys.
    };

    struct ActionSetDesc {
        StringView                     name;
        Optional<platform::CursorMode> cursor{};
        bool                           is_pass_through = false; ///< Sets below keep working.
        Span<const ActionDesc>         actions;
    };

    /** @brief One key of an action and how it is used. */
    struct SlotDesc {
        Binding   binding;
        Trigger   trigger   = Trigger::Press;
        Direction direction = Direction::None;
        bool      invert    = false; ///< Up and down, or the sign of an `Axis`.
        f32       scale     = 1.0f;
        f32       dead_zone = -1.0f; ///< Negative for the value of the settings.
    };

    struct LayoutBindingDesc {
        u32      action = 0; ///< Position in the actions of all sets together.
        SlotDesc slot;
    };

    /** @brief The bindings of an action are its slots, in their order. */
    struct LayoutDesc {
        StringView                    name;
        DeviceKind                    device = DeviceKind::KeyboardMouse;
        Span<const LayoutBindingDesc> bindings;
    };

    /** @brief All sets, actions and layouts. Views borrow the loader. */
    struct InputFiles {
        Span<const ActionSetDesc> sets;
        Span<const LayoutDesc>    layouts;
        bool                      has_errors = false; ///< Some files are missing or wrong, which was logged.
    };

    /** @brief Receives problems that `check_input_files` finds. */
    class InputProblemSink {
    public:
        virtual ~InputProblemSink() = default;

        /** @brief Take one message. Warnings do not make the files unusable. */
        virtual void report(bool is_error, StringView text) = 0;
    };

    /** @brief Whether an action of this kind can use a binding of this device. */
    [[nodiscard]] WG_ENGINE_API bool is_usable(const SlotDesc& slot, ActionKind kind, DeviceKind device) noexcept;

    /** @brief Whether both triggers would fire for the same press. */
    [[nodiscard]] constexpr bool interfere(Trigger first, Trigger second) noexcept {
        const auto is_timed = [](Trigger trigger) { return trigger == Trigger::Tap || trigger == Trigger::Hold; };
        return first == second || (first == Trigger::Press && is_timed(second))
               || (second == Trigger::Press && is_timed(first));
    }

    /** @brief Find all errors in names, limits, bindings and conflicts. Return false if there are any. */
    WG_ENGINE_API bool check_input_files(const InputFiles& files, InputProblemSink& sink);

    /** @brief Reads the actions and layouts. The executable chooses the implementation. */
    class InputLoader {
    public:
        virtual ~InputLoader() = default;

        /** @brief Read all files and log their problems. Later calls replace the result. */
        [[nodiscard]] virtual Result<InputFiles> load(io::FileSystem& files, Allocator& allocator) = 0;

        /** @brief Free the result. */
        virtual void release() = 0;
    };

    /** @brief Reads the cooked files of a project, which needs no YAML parser. */
    class CookedInputLoader final : public InputLoader {
    public:
        static constexpr StringView PATH = "project:/input.wgcooked";

        // Defined in the library, which does not export the virtual table.
        WG_ENGINE_API CookedInputLoader() noexcept;
        WG_ENGINE_API ~CookedInputLoader() override;

        CookedInputLoader(const CookedInputLoader&)            = delete;
        CookedInputLoader& operator=(const CookedInputLoader&) = delete;

        [[nodiscard]] WG_ENGINE_API Result<InputFiles> load(io::FileSystem& files, Allocator& allocator) override;
        WG_ENGINE_API void release() override;

    private:
        struct State;

        [[nodiscard]] Status read(io::FileSystem& files, InputFiles& out_files);

    private:
        State* m_state = nullptr;
    };

    /** @brief Number of a control in cooked files. */
    [[nodiscard]] constexpr u16 pack(Control control) noexcept {
        return static_cast<u16>(static_cast<u16>(control.type) << 8 | control.code);
    }

    [[nodiscard]] constexpr Control unpack(u16 number) noexcept {
        return {static_cast<ControlType>(number >> 8), static_cast<u8>(number)};
    }

    static_assert(static_cast<u8>(InputCursor::Visible) == static_cast<u8>(platform::CursorMode::Normal));
    static_assert(static_cast<u8>(InputCursor::Hidden) == static_cast<u8>(platform::CursorMode::Hidden));
    static_assert(static_cast<u8>(InputCursor::Captured) == static_cast<u8>(platform::CursorMode::Captured));

} // namespace wmoge::input
