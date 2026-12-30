// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/pool.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::rhi::backend {

    /** @brief Pool with its own pages and an exact capacity. */
    template<typename T, typename Tag>
    class ResourcePool {
    public:
        Status initialize(SystemAllocator& allocator, u32 capacity, AllocationMeta meta) noexcept {
            constexpr usize PAGE_SIZE = 64 * 1'024;
            constexpr usize SLOT_SIZE = sizeof(T) + sizeof(wmoge::detail::SlotInfo);
            constexpr usize PER_PAGE  = (PAGE_SIZE - alignof(T)) / SLOT_SIZE;

            const usize pages = (static_cast<usize>(capacity) - 1) / PER_PAGE + 1;
            WG_TRY(m_pages.initialize({
                .page_size     = PAGE_SIZE,
                .initial_pages = pages,
                .max_pages     = pages,
                .domain        = allocator.get_domain(),
            }));
            m_pool.emplace(m_pages, allocator);
            m_capacity = capacity;
            return m_pool->try_reserve(capacity, meta);
        }

        void shutdown() noexcept {
            m_pool.reset();
            m_pages.shutdown();
        }

        [[nodiscard]] Pool<T, Tag>* operator->() noexcept { return &*m_pool; }
        [[nodiscard]] const Pool<T, Tag>* operator->() const noexcept { return &*m_pool; }
        [[nodiscard]] bool is_initialized() const noexcept { return m_pool.has_value(); }

        /** @brief Slots left when the given number of destroyed objects still counts. */
        [[nodiscard]] bool has_space(usize retired = 0) const noexcept { return m_pool->size() + retired < m_capacity; }

    private:
        PageAllocator          m_pages;
        Optional<Pool<T, Tag>> m_pool;
        u32                    m_capacity = 0;
    };

    /** @brief Slots of one bindless table. Slot zero is the fallback. */
    class IndexTable {
    public:
        explicit IndexTable(Allocator& allocator) noexcept
            : m_released(allocator) {}

        Status initialize(u32 capacity, AllocationMeta meta) noexcept {
            m_capacity = capacity;
            return m_released.try_reserve(capacity, meta);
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
