// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/memory/memory_domain.hpp>

namespace wmoge {

    /** @brief Thread-safe native heap allocator. Allocation and release may occur on different threads. */
    class SystemAllocator final : public Allocator {
    public:
        WG_ENGINE_API explicit SystemAllocator(MemoryDomainId domain = 0) noexcept;
        WG_ENGINE_API ~SystemAllocator() override;

        [[nodiscard]] MemoryDomainId get_domain() const noexcept { return m_domain; }

    private:
        WG_ENGINE_API void* try_allocate_impl(usize size, usize alignment, AllocationMeta meta) noexcept override;
        WG_ENGINE_API void deallocate_impl(void* ptr) noexcept override;

    private:
        const MemoryDomainId m_domain;
    };

} // namespace wmoge
