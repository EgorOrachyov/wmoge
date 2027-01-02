// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/export.hpp>
    #include <wmoge/core/format.hpp>
    #include <wmoge/core/span.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>
    #include <wmoge/debug_ui/tweakable.hpp>

    #include <concepts>
    #include <type_traits>

namespace wmoge::debug_ui {

    /** @brief What the player pressed. A panel receives at most one command in a frame. */
    enum class DebugCommand : u8 {
        None,
        Previous,
        Next,
        Decrease,
        Increase,
        Accept,
        Back,
        Pin,
        Text,
        Erase,
    };

    /**
     * @brief Shows lines and controls of one panel. Valid only during the call.
     *
     * Each function adds one line, except `tweakable` for vectors and colors. Controls change the variable of the caller
     * and return true if they did. Labels must be unique only for the reader.
     */
    class DebugPanel {
    public:
        DebugPanel(const DebugPanel&)            = delete;
        DebugPanel& operator=(const DebugPanel&) = delete;

        WG_ENGINE_API void heading(StringView text) noexcept;

        template<typename... Args>
        void text(FormatString<Args...> pattern, Args&&... args) noexcept {
            char buffer[MAX_TEXT_SIZE];
            add_line(format_text(buffer, pattern, std::forward<Args>(args)...), {});
        }

        template<typename T>
        void value(StringView label, const T& value) noexcept {
            char buffer[MAX_TEXT_SIZE];
            add_line(label, format_text(buffer, "{}", value));
        }

        /** @brief Show values in one format, such as "{:.2f} ms". */
        template<typename... Args>
            requires(sizeof...(Args) > 0)
        void value(StringView label, FormatString<Args...> pattern, Args&&... args) noexcept {
            char buffer[MAX_TEXT_SIZE];
            add_line(label, format_text(buffer, pattern, std::forward<Args>(args)...));
        }

        WG_ENGINE_API bool checkbox(StringView label, bool& value) noexcept;

        /** @brief Change a number in steps that suit the limits, or type it. */
        template<typename T>
            requires(std::is_arithmetic_v<T> && !std::same_as<T, bool>)
        bool slider(StringView label, T& value, std::type_identity_t<T> minimum, std::type_identity_t<T> maximum) {
            Number number = to_number(value);
            if (!edit_number(label, number, to_number(minimum), to_number(maximum))) {
                return false;
            }

            if constexpr (std::is_floating_point_v<T>) {
                value = static_cast<T>(number.real);
            } else if constexpr (std::is_signed_v<T>) {
                value = static_cast<T>(number.integer);
            } else {
                value = static_cast<T>(number.natural);
            }

            return true;
        }

        /** @brief Choose one of several names. The function returns the name of an index. */
        template<typename GetName>
            requires(std::is_invocable_r_v<StringView, GetName, u32>)
        bool select(StringView label, u32& index, u32 count, GetName&& get_name) noexcept {
            const Control control    = begin_control();
            const bool    is_changed = choose(control, index, count);
            add_control(control, label, index < count ? StringView(get_name(index)) : StringView("?"));
            return is_changed;
        }

        bool select(StringView label, u32& index, Span<const StringView> names) noexcept {
            return select(label, index, static_cast<u32>(names.size()), [&](u32 i) { return names[i]; });
        }

        /** @brief Choose a value of an enum with consecutive values that end with `Count`. */
        template<detail::TweakableEnum T>
        bool select(StringView label, T& value) noexcept {
            u32 index = static_cast<u32>(value);
            if (!select(label, index, static_cast<u32>(T::Count), [](u32 i) -> StringView {
                    return to_string(static_cast<T>(i));
                })) {
                return false;
            }

            value = static_cast<T>(index);
            return true;
        }

        WG_ENGINE_API bool tweakable(TweakableBase& tweakable) noexcept;

        /** @brief Return true when pressed. */
        WG_ENGINE_API bool button(StringView label) noexcept;

    private:
        friend class DebugMenu;

        static constexpr usize MAX_TEXT_SIZE = 256;
        static constexpr u32   NONE          = ~0u;

        struct Control {
            DebugCommand command     = DebugCommand::None;
            bool         is_fast     = false;
            bool         is_selected = false;
        };

        enum class NumberKind : u8 {
            Signed,
            Unsigned,
            Float,
            Double,
        };

        struct Number {
            NumberKind kind    = NumberKind::Signed;
            i64        integer = 0;
            u64        natural = 0;
            f64        real    = 0.0;
        };

        /** @brief Position of the first line and the part of the panel that is visible. */
        struct View {
            u32  x              = 0; ///< Pixels.
            u32  y              = 0;
            u32  first_line     = 0;
            u32  line_count     = 0;
            u32  selected       = NONE;  ///< Control, or NONE if the panel cannot be used.
            bool is_highlighted = false; ///< The menu has control.
        };

        DebugPanel(DebugMenu& menu, const View& view, const Control& input) noexcept
            : m_menu(menu),
              m_view(view),
              m_input(input) {}

        template<typename T>
        [[nodiscard]] static Number to_number(T value) noexcept {
            if constexpr (std::is_floating_point_v<T>) {
                return {.kind = sizeof(T) == 4 ? NumberKind::Float : NumberKind::Double, .real = f64{value}};
            } else if constexpr (std::is_signed_v<T>) {
                return {.kind = NumberKind::Signed, .integer = value};
            } else {
                return {.kind = NumberKind::Unsigned, .natural = value};
            }
        }

        template<typename... Args>
        [[nodiscard]] static StringView
        format_text(Span<char> buffer, FormatString<Args...> pattern, Args&&... args) noexcept {
            const Result<StringView> text = try_format_to(buffer, pattern, std::forward<Args>(args)...);
            return text ? text.value() : StringView("(too long)");
        }

        [[nodiscard]] WG_ENGINE_API Control begin_control() noexcept;
        WG_ENGINE_API void add_control(const Control& control, StringView label, StringView value) noexcept;
        WG_ENGINE_API void add_line(StringView label, StringView value) noexcept;
        [[nodiscard]] WG_ENGINE_API static bool choose(const Control& control, u32& index, u32 count) noexcept;
        WG_ENGINE_API bool
        edit_number(StringView label, Number& number, const Number& minimum, const Number& maximum) noexcept;
        [[nodiscard]] static StringView format_number(const Number& number, Span<char> buffer) noexcept;
        void draw_line(StringView label, StringView value, u32 color, u32 background) noexcept;

    private:
        DebugMenu& m_menu;
        View       m_view;
        Control    m_input;
        u32        m_line_count    = 0;
        u32        m_control_count = 0;
        u32        m_selected_line = NONE;
    };

} // namespace wmoge::debug_ui

#endif
