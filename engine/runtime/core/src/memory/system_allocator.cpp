// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/system_allocator.hpp>

#include "memory/allocation_tracker_internal.hpp"
#include "memory/memory_domain_internal.hpp"
#include "native_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/numeric.hpp>

#include <limits>
#include <memory>

namespace wmoge {

    using memory::detail::AllocationHeader;

    SystemAllocator::SystemAllocator(MemoryDomainId domain) noexcept
        : m_domain(domain) {}

    SystemAllocator::~SystemAllocator() = default;

    void*
    SystemAllocator::try_allocate_impl(usize size, usize alignment, [[maybe_unused]] AllocationMeta meta) noexcept {
        const usize boundary = alignment < alignof(AllocationHeader) ? alignof(AllocationHeader) : alignment;
        usize       extent   = 0;
        if (!try_add(size, sizeof(AllocationHeader), extent) || !try_add(extent, boundary - 1, extent)
            || extent > static_cast<usize>((std::numeric_limits<isize>::max)())
            || !memory::detail::try_reserve_bytes(m_domain, size)) {
#if WG_ENABLE_STATS
            memory::detail::record_failure();
#endif
            return nullptr;
        }

        void* base = native::allocate(extent);
        if (!base) {
            memory::detail::cancel_reservation(m_domain, size);
#if WG_ENABLE_STATS
            memory::detail::record_failure();
#endif
            return nullptr;
        }

        // Worst-case padding is already reserved. The header ends exactly at the aligned payload.
        void*      payload = static_cast<byte*>(base) + sizeof(AllocationHeader);
        usize      space   = extent - sizeof(AllocationHeader);
        const auto aligned = std::align(boundary, size, payload, space);
        WG_VERIFY(aligned != nullptr);
        auto* header = reinterpret_cast<AllocationHeader*>(static_cast<byte*>(payload) - sizeof(AllocationHeader));
#if WG_ENABLE_MEMORY_TRACKING
        std::construct_at(header, base, size, this, alignment, meta, m_domain);
#else
        std::construct_at(header, base, size);
#endif
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        memory::detail::record_allocation(*header);
#endif
        memory::detail::commit_reservation(m_domain, size);
        return payload;
    }

    void SystemAllocator::deallocate_impl(void* ptr) noexcept {
        auto* header = reinterpret_cast<AllocationHeader*>(static_cast<byte*>(ptr) - sizeof(AllocationHeader));
#if WG_ENABLE_MEMORY_TRACKING
        WG_VERIFY(header->owner == this, "Release through the originating SystemAllocator");
#endif
#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        memory::detail::record_release(*header);
#endif
        const usize size = header->size;
        native::free(header->base);
        memory::detail::release_bytes(m_domain, size);
    }

} // namespace wmoge
