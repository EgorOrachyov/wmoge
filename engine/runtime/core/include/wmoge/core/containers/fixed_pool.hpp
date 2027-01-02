// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/pool_base.hpp>

namespace wmoge {

    /** @brief Inline stable slots. Object addresses remain valid until destruction. */
    template<typename T, usize N, typename Tag = T>
    class FixedPool final : public detail::PoolBase<T, Tag, FixedPool<T, N, Tag>> {
        static_assert(N > 0 && N <= detail::NO_SLOT);
        friend class detail::PoolBase<T, Tag, FixedPool<T, N, Tag>>;

    public:
        FixedPool() noexcept { this->add_slots(N); }
        ~FixedPool() { this->clear(); }

    private:
        auto& info(u32 i) noexcept { return m_slots[i]; }
        const auto& info(u32 i) const noexcept { return m_slots[i]; }
        T* slot(u32 i) noexcept { return m_objects + i; }
        const T* slot(u32 i) const noexcept { return m_objects + i; }

    private:
        detail::SlotInfo m_slots[N];

        union {
            T m_objects[N]; ///< Live only in occupied slots.
        };
    };

} // namespace wmoge
