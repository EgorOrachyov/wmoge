// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/page_allocator.hpp>

#include "memory/allocation_tracker_internal.hpp"
#include "memory/memory_domain_internal.hpp"
#include "native_internal.hpp"

#include <wmoge/core/numeric.hpp>

#include <limits>
#include <memory>

namespace wmoge {

    Status PageAllocator::initialize(PageAllocatorDesc desc) noexcept {
        WG_VERIFY(!m_base);
        const auto info = native::page_info();
        if (!info.size) {
            return StatusCode::InvalidArgument;
        }
        if (!desc.max_pages || desc.initial_pages > desc.max_pages || !desc.page_size || desc.page_size % info.size
            || !is_valid_alignment(desc.page_alignment) || desc.page_size % desc.page_alignment
            || desc.page_alignment > info.granularity) {
            return StatusCode::InvalidArgument;
        }

        usize bytes = 0;
        if (!try_multiply(desc.page_size, desc.max_pages, bytes)
            || bytes > static_cast<usize>((std::numeric_limits<isize>::max)())) {
            return StatusCode::Overflow;
        }
        m_base = native::reserve(bytes);
        if (!m_base) {
#if WG_ENABLE_STATS
            memory::detail::record_failure();
#endif
            return StatusCode::OutOfMemory;
        }

        m_desc  = desc;
        m_stats = {};
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        m_record      = {};
        m_record.base = m_base;
    #if WG_ENABLE_MEMORY_TRACKING
        m_record.owner     = this;
        m_record.alignment = desc.page_alignment;
        m_record.domain    = desc.domain;
        m_record.meta      = WG_ALLOC_META("page reservation");
    #endif
        m_record.reserved = bytes;
        memory::detail::record_allocation(m_record);
#endif
        const Status result = provision(desc.initial_pages);
        if (!result) {
            shutdown();
        }

        return result;
    }

    Status PageAllocator::provision(usize count) noexcept {
        const std::lock_guard lock(m_mutex);
        WG_VERIFY(m_base);
        if (!count) {
            return StatusCode::Ok;
        }

        if (count > max_pages() - m_capacity) {
            return StatusCode::OutOfCapacity;
        }

        const usize bytes = count * page_size();
        byte*       start = m_base + m_capacity * page_size();
        if (!memory::detail::try_reserve_bytes(m_desc.domain, bytes)) {
#if WG_ENABLE_STATS
            memory::detail::record_failure();
#endif
            return StatusCode::OutOfMemory;
        }
        const bool ok = native::commit(start, bytes);
        if (!ok) {
            memory::detail::cancel_reservation(m_desc.domain, bytes);
#if WG_ENABLE_STATS
            memory::detail::record_failure();
#endif
            return StatusCode::OutOfMemory;
        }

        memory::detail::commit_reservation(m_desc.domain, bytes);
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        memory::detail::record_commit(m_record, bytes);
#endif
        for (usize i = count; i > 0; --i) {
            m_head = std::construct_at(reinterpret_cast<Link*>(start + (i - 1) * page_size()), m_head);
        }

        m_capacity += count;
        m_free += count;
        return StatusCode::Ok;
    }

    MemoryBlock PageAllocator::try_acquire() noexcept {
        const std::lock_guard lock(m_mutex);
        if (!m_head) {
            m_stats.fail();
            return {};
        }

        auto* node = m_head;
        m_head     = node->next;
        std::destroy_at(node);
        --m_free;
        m_stats.acquire((m_capacity - m_free) * page_size());
        return {reinterpret_cast<byte*>(node), page_size()};
    }

    void PageAllocator::release(MemoryBlock page) noexcept {
        const std::lock_guard lock(m_mutex);
        const auto            offset = reinterpret_cast<uptr>(page.data) - reinterpret_cast<uptr>(m_base);
        WG_VERIFY(
            m_free < m_capacity && page.size == page_size() && offset < m_capacity * page_size()
            && offset % page_size() == 0
        );
        m_head = std::construct_at(reinterpret_cast<Link*>(page.data), m_head);
        ++m_free;
        m_stats.release((m_capacity - m_free) * page_size());
    }

    void PageAllocator::shutdown() noexcept {
        if (!m_base) {
            return;
        }

        WG_VERIFY(m_capacity == m_free);
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        memory::detail::record_release(m_record);
#endif
        const bool ok = native::release(m_base, page_size() * max_pages());
        WG_VERIFY(ok);
        if (m_capacity) {
            memory::detail::release_bytes(m_desc.domain, m_capacity * page_size());
        }

        m_base     = nullptr;
        m_head     = nullptr;
        m_desc     = {};
        m_capacity = m_free = 0;
    }

} // namespace wmoge
