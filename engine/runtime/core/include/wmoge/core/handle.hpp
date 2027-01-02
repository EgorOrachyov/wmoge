// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

namespace wmoge {

    namespace detail {

        template<typename, typename, typename>
        class PoolBase;

    } // namespace detail

    /** @brief Process-local slot identity. Resolve only through the issuing pool. */
    template<typename Tag>
    class Handle {
    public:
        constexpr Handle() noexcept                             = default;
        constexpr bool operator==(const Handle&) const noexcept = default;

        constexpr explicit operator bool() const noexcept { return !is_null(); }
        [[nodiscard]] constexpr bool is_null() const noexcept { return m_generation == 0; }
        [[nodiscard]] constexpr u64 hash() const noexcept { return (static_cast<u64>(m_generation) << 32) | m_index; }

    private:
        template<typename, typename, typename>
        friend class detail::PoolBase;

        constexpr Handle(u32 index, u32 generation) noexcept
            : m_index(index),
              m_generation(generation) {}

        u32 m_index      = 0;
        u32 m_generation = 0;
    };

    static_assert(sizeof(Handle<void>) == 8);

} // namespace wmoge
