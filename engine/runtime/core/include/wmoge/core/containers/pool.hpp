// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/pool_base.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/memory/page_allocator.hpp>

namespace wmoge {

    /**
     * @brief Stable objects in explicitly acquired pages. Empty until reserved.
     * Both allocators must outlive the pool. Initialize the pages before the first reservation.
     */
    template<typename T, typename Tag = T>
    class Pool final : public detail::PoolBase<T, Tag, Pool<T, Tag>> {
        friend class detail::PoolBase<T, Tag, Pool<T, Tag>>;
        using Info = detail::SlotInfo;

    public:
        Pool(PageAllocator& pages, Allocator& directory) noexcept
            : m_pages(pages),
              m_directory(directory) {}
        ~Pool() { release(); }

        Status try_reserve(usize n, AllocationMeta meta) noexcept {
            if (n <= this->capacity()) {
                return StatusCode::Ok;
            }

            if (!m_per_page) {
                compute_layout();
            }

            if (!m_per_page || n > detail::NO_SLOT) {
                return StatusCode::OutOfCapacity;
            }

            const usize needed = 1 + (n - 1) / m_per_page;
            if (needed > m_pages.max_pages() || needed > detail::NO_SLOT / m_per_page) {
                return StatusCode::OutOfCapacity;
            }

            if (!m_blocks) {
                m_blocks = try_allocate_storage<MemoryBlock>(m_directory, m_pages.max_pages(), meta);
                if (!m_blocks) {
                    return StatusCode::OutOfMemory;
                }
            }

            for (usize i = m_count; i < needed; ++i) {
                auto block = m_pages.try_acquire();
                if (!block) {
                    while (i > m_count) {
                        m_pages.release(m_blocks[--i]);
                    }

                    if (!m_count) {
                        m_directory.deallocate(m_blocks);
                        m_blocks = nullptr;
                    }

                    return StatusCode::OutOfCapacity;
                }

                std::construct_at(m_blocks + i, block);
                auto* metadata = detail::start_storage<Info>(block.data, m_per_page * sizeof(Info));
                for (usize j = 0; j < m_per_page; ++j) {
                    std::construct_at(metadata + j);
                }
            }

            m_count = needed;
            this->add_slots(needed * m_per_page - this->capacity());
            return StatusCode::Ok;
        }

        void reserve(usize n, AllocationMeta meta) { WG_VERIFY(try_reserve(n, meta)); }

        /** @brief Destroy all objects and return the pages. Drop old handles, as a later reservation may match them. */
        void release() noexcept {
            this->clear();
            this->remove_slots();
            for (usize i = 0; i < m_count; ++i) {
                m_pages.release(m_blocks[i]);
            }

            m_directory.deallocate(m_blocks);
            m_blocks   = nullptr;
            m_count    = 0;
            m_per_page = 0;
        }

    private:
        /** @brief Fit slots into a page. Leaves none if a page is too small, misaligned or not initialized. */
        void compute_layout() noexcept {
            const usize bytes = m_pages.page_size();
            if (m_pages.page_alignment() < alignof(T) || m_pages.page_alignment() < alignof(Info)) {
                return;
            }

            m_per_page = bytes / (sizeof(T) + sizeof(Info));
            while (m_per_page) {
                if (try_align_up(m_per_page * sizeof(Info), alignof(T), m_offset)
                    && m_offset <= bytes - m_per_page * sizeof(T)) {
                    break;
                }

                --m_per_page;
            }
        }

        Info& info(u32 i) noexcept { return reinterpret_cast<Info*>(m_blocks[i / m_per_page].data)[i % m_per_page]; }

        const Info& info(u32 i) const noexcept {
            return reinterpret_cast<const Info*>(m_blocks[i / m_per_page].data)[i % m_per_page];
        }

        T* slot(u32 i) noexcept {
            return reinterpret_cast<T*>(m_blocks[i / m_per_page].data + m_offset + (i % m_per_page) * sizeof(T));
        }

        const T* slot(u32 i) const noexcept {
            return reinterpret_cast<const T*>(m_blocks[i / m_per_page].data + m_offset + (i % m_per_page) * sizeof(T));
        }

    private:
        PageAllocator& m_pages;
        Allocator&     m_directory;
        MemoryBlock*   m_blocks   = nullptr;
        usize          m_count    = 0;
        usize          m_per_page = 0;
        usize          m_offset   = 0;
    };

} // namespace wmoge
