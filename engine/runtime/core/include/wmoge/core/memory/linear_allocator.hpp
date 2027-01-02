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

    /** @brief Single-owner bump allocator. Reset invalidates all borrows. */
    class LinearAllocator {
    public:
        LinearAllocator() noexcept = default;

        explicit LinearAllocator(MemoryBlock storage) noexcept
            : m_storage(storage) {
            WG_VERIFY(storage.data || !storage.size);
        }

        LinearAllocator(const LinearAllocator&)            = delete;
        LinearAllocator& operator=(const LinearAllocator&) = delete;

        [[nodiscard]] void* try_allocate(usize size, usize alignment = Allocator::DEFAULT_ALIGNMENT) noexcept {
            WG_VERIFY(size && is_valid_alignment(alignment));
            usize space = remaining();
            if (size <= space) {
                void* ptr = m_storage.data + m_used;
                if (std::align(alignment, size, ptr, space)) {
                    m_used = capacity() - space + size;
                    m_stats.acquire(m_used);
                    return ptr;
                }
            }

            m_stats.fail();
            return nullptr;
        }

        [[nodiscard]] void* allocate(usize size, usize alignment = Allocator::DEFAULT_ALIGNMENT) noexcept {
            auto* ptr = try_allocate(size, alignment);
            WG_VERIFY(ptr);
            return ptr;
        }

        void reset() noexcept {
            m_used = 0;
            m_stats.reset();
        }

        /** @brief Start over with other storage. An empty block leaves no capacity. */
        void reset(MemoryBlock storage) noexcept {
            WG_VERIFY(storage.data || !storage.size);
            m_storage = storage;
            reset();
        }

        [[nodiscard]] usize capacity() const noexcept { return m_storage.size; }
        [[nodiscard]] usize used() const noexcept { return m_used; }
        [[nodiscard]] usize remaining() const noexcept { return capacity() - m_used; }
        [[nodiscard]] memory::AllocationCounters get_stats() const noexcept { return m_stats.get(); }

    private:
        MemoryBlock          m_storage;
        usize                m_used = 0;
        WG_NO_UNIQUE_ADDRESS memory::detail::LocalStats m_stats;
    };

} // namespace wmoge
