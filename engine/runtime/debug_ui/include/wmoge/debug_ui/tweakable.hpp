// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/color.hpp>
#include <wmoge/math/vec.hpp>

#include <algorithm>
#include <concepts>
#include <type_traits>

#if WG_ENABLE_NON_RETAIL

namespace wmoge::debug_ui {

    class DebugMenu;
    class DebugPanel;

    enum class TweakableKind : u8 {
        Bool,
        Signed,
        Unsigned,
        Enum,
        Float, ///< One number or a vector.
        Color,
    };

    /** @brief Storage for every type of a tweakable. */
    struct TweakableValue {
        i64 integer    = 0; ///< Bool, whole number or enum.
        f32 numbers[4] = {};

        constexpr bool operator==(const TweakableValue&) const noexcept = default;
    };

    /** @brief Part of a tweakable that does not depend on its type. */
    class TweakableBase {
    public:
        TweakableBase(const TweakableBase&)            = delete;
        TweakableBase& operator=(const TweakableBase&) = delete;

        [[nodiscard]] StringView get_name() const noexcept { return m_name; }
        [[nodiscard]] bool is_changed() const noexcept { return m_value != m_default; }

    protected:
        using GetName = StringView (*)(u32) noexcept;

        constexpr TweakableBase(
            StringView            name,
            TweakableKind         kind,
            const TweakableValue& value,
            const TweakableValue& minimum,
            const TweakableValue& maximum,
            u32                   component_count,
            GetName               get_name = nullptr
        ) noexcept
            : m_name(name),
              m_get_name(get_name),
              m_kind(kind),
              m_component_count(component_count),
              m_value(value),
              m_default(value),
              m_minimum(minimum),
              m_maximum(maximum) {}
        ~TweakableBase() = default;

        [[nodiscard]] const TweakableValue& read() const noexcept {
            WG_ASSERT(
                get_execution_context().allow_frame_data,
                "A background task must not read a tweakable. Copy the value when starting the task"
            );
            return m_value;
        }

    private:
        friend class DebugMenu;
        friend class DebugPanel;

        StringView     m_name;
        GetName        m_get_name; ///< Names of an enum.
        TweakableKind  m_kind;
        u32            m_component_count;
        TweakableValue m_value;
        TweakableValue m_default;
        TweakableValue m_minimum;
        TweakableValue m_maximum;
    };

    namespace detail {

        template<typename T>
        concept TweakableEnum = std::is_enum_v<T> && requires(T value) {
            T::Count;
            { to_string(value) } -> std::convertible_to<StringView>;
        };

        template<typename T>
        concept TweakableInteger = std::same_as<T, i32> || std::same_as<T, u32>;

        template<typename T>
        concept TweakableVector =
            std::same_as<T, f32> || std::same_as<T, Vec2> || std::same_as<T, Vec3> || std::same_as<T, Vec4>;

        template<typename T>
        concept TweakableType = std::same_as<T, bool> || std::same_as<T, Color> || TweakableEnum<T>
                                || TweakableInteger<T> || TweakableVector<T>;

        /** @brief Stop the compilation, because a constant expression cannot call this function. */
        inline void report_default_outside_limits() noexcept {}

        template<typename T>
        [[nodiscard]] constexpr TweakableValue to_tweakable_value(const T& value) noexcept {
            if constexpr (std::same_as<T, f32>) {
                return {.numbers = {value}};
            } else if constexpr (std::same_as<T, Vec2>) {
                return {.numbers = {value.x, value.y}};
            } else if constexpr (std::same_as<T, Vec3>) {
                return {.numbers = {value.x, value.y, value.z}};
            } else if constexpr (std::same_as<T, Vec4>) {
                return {.numbers = {value.x, value.y, value.z, value.w}};
            } else if constexpr (std::same_as<T, Color>) {
                return {.numbers = {value.r, value.g, value.b, value.a}};
            } else {
                return {.integer = static_cast<i64>(value)};
            }
        }

    } // namespace detail

    /**
     * @brief Value that the debug UI can change. Declare it with WG_TWEAKABLE, because Shipping has a constant instead.
     * @par Thread safety
     * Changes only in `begin_frame`. Frame jobs may read it, background tasks must not.
     */
    template<detail::TweakableType T>
    class Tweakable final : public TweakableBase {
    public:
        constexpr Tweakable(StringView name, T value) noexcept
            requires(std::same_as<T, bool>)
            : TweakableBase(name, TweakableKind::Bool, detail::to_tweakable_value(value), {}, {}, 1) {}

        constexpr Tweakable(StringView name, T value) noexcept
            requires(detail::TweakableEnum<T>)
            : TweakableBase(
                  name,
                  TweakableKind::Enum,
                  detail::to_tweakable_value(value),
                  {},
                  {.integer = static_cast<i64>(T::Count) - 1},
                  1,
                  [](u32 index) noexcept -> StringView { return to_string(static_cast<T>(index)); }
              ) {}

        constexpr Tweakable(StringView name, T value) noexcept
            requires(std::same_as<T, Color>)
            : TweakableBase(
                  name,
                  TweakableKind::Color,
                  detail::to_tweakable_value(value),
                  {},
                  {.numbers = {std::max(value.r, 1.0f), std::max(value.g, 1.0f), std::max(value.b, 1.0f), 1.0f}},
                  4
              ) {}

        constexpr Tweakable(StringView name, T value, T minimum, T maximum) noexcept
            requires(detail::TweakableInteger<T>)
            : TweakableBase(
                  name,
                  std::is_signed_v<T> ? TweakableKind::Signed : TweakableKind::Unsigned,
                  detail::to_tweakable_value(value),
                  detail::to_tweakable_value(minimum),
                  detail::to_tweakable_value(maximum),
                  1
              ) {
            if (value < minimum || value > maximum) {
                detail::report_default_outside_limits();
            }
        }

        /** @brief The limits apply to every component. */
        constexpr Tweakable(StringView name, T value, f32 minimum, f32 maximum) noexcept
            requires(detail::TweakableVector<T>)
            : TweakableBase(
                  name,
                  TweakableKind::Float,
                  detail::to_tweakable_value(value),
                  {.numbers = {minimum, minimum, minimum, minimum}},
                  {.numbers = {maximum, maximum, maximum, maximum}},
                  sizeof(T) / sizeof(f32)
              ) {
            const TweakableValue numbers = detail::to_tweakable_value(value);
            for (usize i = 0; i < sizeof(T) / sizeof(f32); ++i) {
                if (!(numbers.numbers[i] >= minimum && numbers.numbers[i] <= maximum)) {
                    detail::report_default_outside_limits();
                }
            }
        }

        operator T() const noexcept {
            const TweakableValue& value = read();
            if constexpr (std::same_as<T, f32>) {
                return value.numbers[0];
            } else if constexpr (std::same_as<T, Vec2>) {
                return {value.numbers[0], value.numbers[1]};
            } else if constexpr (std::same_as<T, Vec3>) {
                return {value.numbers[0], value.numbers[1], value.numbers[2]};
            } else if constexpr (std::same_as<T, Vec4> || std::same_as<T, Color>) {
                return {value.numbers[0], value.numbers[1], value.numbers[2], value.numbers[3]};
            } else if constexpr (std::same_as<T, bool>) {
                return value.integer != 0;
            } else {
                return static_cast<T>(value.integer);
            }
        }
    };

} // namespace wmoge::debug_ui

    /**
     * @brief Declare a value at namespace scope of a source file: type, name, default and, for numbers, both limits.
     * Shipping has only a constant. Where a template needs the plain type, write `f32(NAME)`.
     */
    #define WG_TWEAKABLE(type, name, ...)                                                                              \
        [[maybe_unused]] static constinit ::wmoge::debug_ui::Tweakable<type> name(#name, __VA_ARGS__)

#else
    #define WG_TWEAKABLE(type, name, value, ...) [[maybe_unused]] static constexpr type name = value
#endif
