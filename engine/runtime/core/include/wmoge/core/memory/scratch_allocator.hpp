// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/page_allocator.hpp>

#include <memory>

namespace wmoge {

    /** @brief Single-owner temporary storage. Reset returns all pages after consumers retire. */
    class ScratchAllocator {
        /** @brief Links the current scratch page to the previous page for bulk release. */
        struct Page {
            Page* previous;
        };

    public:
        explicit ScratchAllocator(PageAllocator& pages) noexcept
            : m_pages(pages) {}
        ~ScratchAllocator() { reset(); }

        ScratchAllocator(const ScratchAllocator&)            = delete;
        ScratchAllocator& operator=(const ScratchAllocator&) = delete;

        [[nodiscard]] void* try_allocate(usize size, usize alignment = Allocator::DEFAULT_ALIGNMENT) noexcept {
            WG_VERIFY(size && is_valid_alignment(alignment));
            if (m_current) {
                if (void* ptr = bump(size, alignment)) {
                    return ptr;
                }
            }

            usize offset = 0;
            if (!try_align_up(sizeof(Page), alignment, offset) || offset > m_pages.page_size()
                || size > m_pages.page_size() - offset || alignment > m_pages.page_alignment()) {
                m_stats.fail();
                return nullptr;
            }

            const auto page = m_pages.try_acquire();
            if (!page) {
                m_stats.fail();
                return nullptr;
            }

            m_current = std::construct_at(reinterpret_cast<Page*>(page.data), m_current);
            m_offset  = sizeof(Page);
            ++m_count;
            return bump(size, alignment);
        }

        [[nodiscard]] void* allocate(usize size, usize alignment = Allocator::DEFAULT_ALIGNMENT) noexcept {
            auto* ptr = try_allocate(size, alignment);
            WG_VERIFY(ptr);
            return ptr;
        }

        void reset() noexcept {
            while (m_current) {
                auto* page = m_current;
                m_current  = page->previous;
                std::destroy_at(page);
                m_pages.release({reinterpret_cast<byte*>(page), m_pages.page_size()});
            }

            m_count = m_used = m_offset = 0;
            m_stats.reset();
        }

        [[nodiscard]] usize used() const noexcept { return m_used; }
        [[nodiscard]] usize page_count() const noexcept { return m_count; }
        [[nodiscard]] memory::AllocationCounters get_stats() const noexcept { return m_stats.get(); }

    private:
        void* bump(usize size, usize alignment) noexcept {
            usize remaining = m_pages.page_size() - m_offset;
            if (size > remaining) {
                return nullptr;
            }

            void* ptr = reinterpret_cast<byte*>(m_current) + m_offset;
            if (!std::align(alignment, size, ptr, remaining)) {
                return nullptr;
            }

            const usize end = m_pages.page_size() - remaining + size;
            m_used += end - m_offset;
            m_offset = end;
            m_stats.acquire(m_used);
            return ptr;
        }

    private:
        PageAllocator&       m_pages;
        Page*                m_current = nullptr;
        usize                m_offset  = 0;
        usize                m_count   = 0;
        usize                m_used    = 0;
        WG_NO_UNIQUE_ADDRESS memory::detail::LocalStats m_stats;
    };

} // namespace wmoge
