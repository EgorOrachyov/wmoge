// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/allocation_stats.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/memory/memory_block.hpp>

#include <memory>

namespace wmoge {

    /** @brief Exclusive storage and alignment for fixed-size raw slots. */
    struct PoolAllocatorDesc {
        MemoryBlock storage;                                       ///< Borrowed until destruction.
        usize       slot_size;                                     ///< Requested payload in bytes.
        usize       slot_alignment = Allocator::DEFAULT_ALIGNMENT; ///< Required power-of-two alignment.
    };

    /** @brief Intrusive free list in borrowed storage. No element ownership. */
    class PoolAllocator {
        /** @brief Links unused storage only while it belongs to the free list. */
        struct Link {
            Link* next;
        };

    public:
        explicit PoolAllocator(PoolAllocatorDesc desc) noexcept
            : m_size(desc.slot_size) {
            WG_VERIFY(m_size && is_valid_alignment(desc.slot_alignment));
            usize alignment = desc.slot_alignment < alignof(Link) ? alignof(Link) : desc.slot_alignment;
            WG_VERIFY(try_align_up(m_size < sizeof(Link) ? sizeof(Link) : m_size, alignment, m_stride));
            if (desc.storage.empty()) {
                return;
            }

            void* start = desc.storage.data;
            usize space = desc.storage.size;
            if (!std::align(alignment, m_stride, start, space)) {
                return;
            }

            m_start    = static_cast<byte*>(start);
            m_capacity = space / m_stride;
            for (usize i = m_capacity; i > 0; --i) {
                push(m_start + (i - 1) * m_stride);
            }
        }

        PoolAllocator(const PoolAllocator&)            = delete;
        PoolAllocator& operator=(const PoolAllocator&) = delete;

        [[nodiscard]] void* try_allocate() noexcept {
            if (!m_head) {
                m_stats.fail();
                return nullptr;
            }

            auto* node = m_head;
            m_head     = node->next;
            std::destroy_at(node);
            ++m_used;
            m_stats.acquire(m_used * m_size);
            return node;
        }

        [[nodiscard]] void* allocate() noexcept {
            auto* ptr = try_allocate();
            WG_VERIFY(ptr);
            return ptr;
        }

        void deallocate(void* ptr) noexcept {
            if (!ptr) {
                return;
            }

            const usize offset = reinterpret_cast<uptr>(ptr) - reinterpret_cast<uptr>(m_start);
            WG_VERIFY(m_used && offset < m_capacity * m_stride && offset % m_stride == 0);
            push(ptr);
            --m_used;
            m_stats.release(m_used * m_size);
        }

        [[nodiscard]] usize capacity() const noexcept { return m_capacity; }
        [[nodiscard]] usize slot_size() const noexcept { return m_size; }
        [[nodiscard]] usize used() const noexcept { return m_used; }
        [[nodiscard]] usize available() const noexcept { return m_capacity - m_used; }
        [[nodiscard]] memory::AllocationCounters get_stats() const noexcept { return m_stats.get(); }

    private:
        void push(void* ptr) noexcept { m_head = std::construct_at(static_cast<Link*>(ptr), m_head); }

    private:
        Link*                m_head  = nullptr;
        byte*                m_start = nullptr;
        usize                m_size;
        usize                m_stride   = 0;
        usize                m_capacity = 0;
        usize                m_used     = 0;
        WG_NO_UNIQUE_ADDRESS memory::detail::LocalStats m_stats;
    };

} // namespace wmoge
