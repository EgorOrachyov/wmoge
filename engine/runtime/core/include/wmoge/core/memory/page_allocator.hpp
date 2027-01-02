// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/allocation_stats.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/memory/memory_block.hpp>

#include <mutex>

namespace wmoge {

    /** @brief Native-page multiples reserved once and provisioned in a growing prefix. */
    struct PageAllocatorDesc {
        usize          page_size      = 0;                            ///< Logical page size in bytes.
        usize          page_alignment = Allocator::DEFAULT_ALIGNMENT; ///< Required power-of-two alignment.
        usize          initial_pages  = 0;                            ///< Accessible at initialization.
        usize          max_pages      = 0;                            ///< Reservation limit.
        MemoryDomainId domain         = 0;                            ///< Charged for provisioned bytes.
    };

    /** @brief Stable virtual reservation. Coordinate initialization and shutdown with all clients. */
    class PageAllocator {
        /** @brief Links unused storage only while it belongs to the free list. */
        struct Link {
            Link* next;
        };

    public:
        PageAllocator() = default;

        ~PageAllocator() { shutdown(); }

        PageAllocator(const PageAllocator&)            = delete;
        PageAllocator& operator=(const PageAllocator&) = delete;
        WG_ENGINE_API Status initialize(PageAllocatorDesc desc) noexcept;
        WG_ENGINE_API Status provision(usize count) noexcept;
        WG_ENGINE_API void shutdown() noexcept;
        [[nodiscard]] WG_ENGINE_API MemoryBlock try_acquire() noexcept;

        [[nodiscard]] MemoryBlock acquire() noexcept {
            auto page = try_acquire();
            WG_VERIFY(page);
            return page;
        }

        WG_ENGINE_API void release(MemoryBlock page) noexcept;

        [[nodiscard]] usize page_size() const noexcept { return m_desc.page_size; }
        [[nodiscard]] usize max_pages() const noexcept { return m_desc.max_pages; }

        /** @brief Largest power of two dividing every page address, including pages provisioned later. */
        [[nodiscard]] usize page_alignment() const noexcept {
            const usize bits = reinterpret_cast<uptr>(m_base) | page_size();
            return bits & (~bits + 1);
        }

        [[nodiscard]] usize capacity() const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_capacity;
        }

        [[nodiscard]] usize available() const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_free;
        }

        [[nodiscard]] usize used() const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_capacity - m_free;
        }

        [[nodiscard]] memory::AllocationCounters get_stats() const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_stats.get();
        }

    private:
        mutable std::mutex   m_mutex;
        PageAllocatorDesc    m_desc{};
        byte*                m_base     = nullptr;
        Link*                m_head     = nullptr;
        usize                m_capacity = 0;
        usize                m_free     = 0;
        WG_NO_UNIQUE_ADDRESS memory::detail::LocalStats m_stats;
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        memory::detail::AllocationHeader m_record{};
#endif
    };

} // namespace wmoge
