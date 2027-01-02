// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>

namespace wmoge {
    namespace memory::detail {
#if !WG_ENABLE_MEMORY_TRACKING && !WG_ENABLE_STATS
        static_assert(sizeof(AllocationHeader) == sizeof(void*) + sizeof(usize));
#endif

#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
        void record_allocation(AllocationHeader& header) noexcept;
        void record_commit(AllocationHeader& header, usize size) noexcept;
        void record_release(AllocationHeader& header) noexcept;
#endif
#if WG_ENABLE_STATS
        void record_failure() noexcept;
#endif

    } // namespace memory::detail
} // namespace wmoge
