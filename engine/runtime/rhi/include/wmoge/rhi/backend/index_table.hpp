// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::rhi::backend {

    /** @brief Slots of one bindless table. Slot zero is the fallback. */
    class IndexTable {
    public:
        explicit IndexTable(Allocator& allocator) noexcept
            : m_released(allocator) {}

        Status try_reserve(u32 capacity, AllocationMeta meta) noexcept {
            WG_TRY(m_released.try_reserve(capacity, meta));
            m_capacity = capacity;
            return StatusCode::Ok;
        }

        [[nodiscard]] bool has_space() const noexcept { return m_next < m_capacity || !m_released.empty(); }

        /** @brief Used slots without the fallback. */
        [[nodiscard]] u32 get_size() const noexcept { return m_next - 1 - static_cast<u32>(m_released.size()); }

        /** @brief Requires a free slot. */
        [[nodiscard]] u32 acquire() noexcept {
            if (m_released.empty()) {
                return m_next++;
            }

            const u32 index = m_released.back();
            m_released.pop_back();
            return index;
        }

        /** @brief Zero stands for a resource without a slot. */
        void release(u32 index) noexcept {
            if (index != 0) {
                m_released.push_back(index);
            }
        }

    private:
        Array<u32> m_released;
        u32        m_next     = 1;
        u32        m_capacity = 0;
    };

} // namespace wmoge::rhi::backend
