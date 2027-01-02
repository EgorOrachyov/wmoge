// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocation_meta.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::memory {

    namespace detail {

        /** @brief Retains the native allocation and charge, with optional links to the live allocation list. */
        struct AllocationHeader {
            void* base;
            usize size;
#if WG_ENABLE_MEMORY_TRACKING
            const void*       owner;
            usize             alignment;
            AllocationMeta    meta;
            MemoryDomainId    domain;
            u64               sequence = 0;
            AllocationHeader* previous = nullptr;
            AllocationHeader* next     = nullptr;
#endif
#if WG_ENABLE_STATS || WG_ENABLE_MEMORY_TRACKING
            usize reserved = 0;
#endif
        };

    } // namespace detail

    /** @brief Snapshot for a leak callback. Addresses identify storage and must never be dereferenced. */
    struct AllocationRecord {
        u64            sequence;  ///< Process-wide allocation sequence, starting at one.
        uptr           address;   ///< Payload address at the time of collection.
        uptr           allocator; ///< Originating allocator identity.
        usize          size;      ///< Requested bytes.
        usize          alignment; ///< Requested alignment in bytes.
        MemoryDomainId domain;    ///< Domain charged for the allocation.
        usize          reserved;  ///< Virtual reservation extent, zero for heap storage.
        AllocationMeta meta;      ///< Borrowed label and location must outlive reporting.
    };

    /**
     * @brief Configure at a quiescent boundary. The callback and context are borrowed until shutdown.
     * Records are valid only during the call. Keep the callback allocation-free and do not reenter reporting.
     */
    struct TrackingDesc {
        void* context                                            = nullptr; ///< Passed unchanged to the callback.
        void (*on_leak)(void*, const AllocationRecord&) noexcept = nullptr; ///< Null selects native emergency output.
    };

#if WG_ENABLE_MEMORY_TRACKING

    /** @brief Configure reporting without resetting bootstrap records or counters. */
    WG_ENGINE_API void initialize_tracking(TrackingDesc desc = {}) noexcept;

    /** @brief Detach reporting resources at quiescence. Tracking continues for late releases. */
    WG_ENGINE_API void shutdown_tracking() noexcept;
    [[nodiscard]] WG_ENGINE_API u64 get_allocation_sequence() noexcept;

    /** @brief Report newer survivors up to entry. Concurrent releases can affect the count. */
    [[nodiscard]] WG_ENGINE_API usize report_leaks_since(u64 sequence) noexcept;

    /** @brief Report and count all outstanding allocations at quiescent shutdown. */
    [[nodiscard]] WG_ENGINE_API usize report_leaks() noexcept;
#else
    inline void initialize_tracking(TrackingDesc = {}) noexcept {}
    inline void shutdown_tracking() noexcept {}

    [[nodiscard]] inline constexpr u64 get_allocation_sequence() noexcept {
        return 0;
    }

    [[nodiscard]] inline constexpr usize report_leaks_since(u64) noexcept {
        return 0;
    }

    [[nodiscard]] inline constexpr usize report_leaks() noexcept {
        return 0;
    }
#endif

} // namespace wmoge::memory
