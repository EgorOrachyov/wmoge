// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <type_traits>

namespace wmoge {

    /** @brief A set of bits from one scoped enum. Raw bit conversion is explicit. */
    template<typename E>
    class Flags {
    public:
        using Underlying = std::underlying_type_t<E>;

        static_assert(!std::is_convertible_v<E, Underlying>, "Flags requires a scoped enum");
        static_assert(std::is_unsigned_v<Underlying> && !std::is_same_v<Underlying, bool>);

        constexpr Flags() noexcept = default;

        constexpr Flags(E flag) noexcept
            : m_bits(static_cast<Underlying>(flag)) {}

        [[nodiscard]] static constexpr Flags from_bits(Underlying bits) noexcept {
            Flags flags;
            flags.m_bits = bits;
            return flags;
        }

        [[nodiscard]] constexpr Underlying bits() const noexcept { return m_bits; }
        [[nodiscard]] constexpr bool empty() const noexcept { return m_bits == 0; }
        [[nodiscard]] constexpr bool has(E flag) const noexcept { return has_any(flag); }
        [[nodiscard]] constexpr bool has_any(Flags flags) const noexcept { return (m_bits & flags.m_bits) != 0; }

        [[nodiscard]] constexpr bool has_all(Flags flags) const noexcept {
            return (m_bits & flags.m_bits) == flags.m_bits;
        }

        constexpr void set(Flags flags) noexcept { m_bits |= flags.m_bits; }
        constexpr void remove(Flags flags) noexcept { m_bits = static_cast<Underlying>(m_bits & ~flags.m_bits); }
        constexpr void clear() noexcept { m_bits = 0; }

        constexpr bool operator==(const Flags&) const noexcept = default;

        constexpr Flags& operator|=(Flags rhs) noexcept {
            set(rhs);
            return *this;
        }

        constexpr Flags& operator&=(Flags rhs) noexcept {
            m_bits &= rhs.m_bits;
            return *this;
        }

        constexpr Flags& operator^=(Flags rhs) noexcept {
            m_bits ^= rhs.m_bits;
            return *this;
        }

        friend constexpr Flags operator|(Flags lhs, Flags rhs) noexcept { return lhs |= rhs; }
        friend constexpr Flags operator&(Flags lhs, Flags rhs) noexcept { return lhs &= rhs; }
        friend constexpr Flags operator^(Flags lhs, Flags rhs) noexcept { return lhs ^= rhs; }

    private:
        Underlying m_bits = 0;
    };

} // namespace wmoge
