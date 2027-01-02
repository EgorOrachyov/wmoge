// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <compare>

namespace wmoge {

    /** @brief Persistent 128-bit identity in canonical byte order. */
    struct Uuid {
        u8 bytes[16]{}; ///< Most significant byte first.
        constexpr auto operator<=>(const Uuid&) const noexcept = default;

        [[nodiscard]] constexpr bool is_null() const noexcept { return *this == Uuid{}; }
        constexpr explicit operator bool() const noexcept { return !is_null(); }
    };

    static_assert(sizeof(Uuid) == 16);

    /** @brief Strong type separating persistent identity domains. */
    template<typename T>
    class PersistentId {
    public:
        constexpr PersistentId() noexcept = default;

        explicit constexpr PersistentId(Uuid id) noexcept
            : m_id(id) {}

        constexpr auto operator<=>(const PersistentId&) const noexcept = default;

        constexpr explicit operator bool() const noexcept { return !is_null(); }
        [[nodiscard]] constexpr bool is_null() const noexcept { return m_id.is_null(); }
        [[nodiscard]] constexpr Uuid uuid() const noexcept { return m_id; }

    private:
        Uuid m_id{};
    };

} // namespace wmoge
