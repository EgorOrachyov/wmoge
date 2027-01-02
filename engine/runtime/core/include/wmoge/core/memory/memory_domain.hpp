// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_budget.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge {

    /** @brief Stable domain registry index. Zero identifies the root. */
    using MemoryDomainId = u32;

    /** @brief Immutable domain settings registered during single-threaded initialization. */
    struct MemoryDomainDesc {
        StringView     name;       ///< Nonempty static-lifetime name.
        MemoryDomainId parent = 0; ///< Existing parent, defaulting to root.
        MemoryBudget   budget{};   ///< Limits shared by the domain and its descendants.
    };

    /** @brief Completed backing allocations in a subtree. Zero when statistics are disabled. */
    struct MemoryDomainStats {
        usize current_bytes    = 0; ///< Live bytes, excluding pending reservations.
        usize peak_bytes       = 0; ///< High-water mark in bytes.
        u64   allocation_count = 0; ///< Cumulative successful allocations.
    };

    namespace memory {
        [[nodiscard]] WG_ENGINE_API Result<MemoryDomainId> register_domain(const MemoryDomainDesc& desc) noexcept;
        [[nodiscard]] WG_ENGINE_API MemoryDomainStats get_domain_stats(MemoryDomainId id) noexcept;

        /** @brief Return the number of domains. Their IDs start with zero, which is the root. */
        [[nodiscard]] WG_ENGINE_API u32 get_domain_count() noexcept;
        [[nodiscard]] WG_ENGINE_API StringView get_domain_name(MemoryDomainId id) noexcept;
    } // namespace memory

} // namespace wmoge
