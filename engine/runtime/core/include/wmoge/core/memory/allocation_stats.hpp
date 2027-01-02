// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::memory {

    /** @brief Aggregate counters for one level of allocation. */
    struct AllocationCounters {
        usize current_bytes = 0; ///< Live requested bytes.
        usize peak_bytes    = 0; ///< Maximum concurrent requested bytes.
        u64   allocations   = 0; ///< Successful requests since bootstrap.
        u64   releases      = 0; ///< Released allocations since bootstrap.
        u64   failures      = 0; ///< Rejected requests and native failures.
    };

    namespace detail {

        /** @brief Counts allocator-local activity at the same synchronization boundary as the owner. */
        class LocalStats {
        public:
#if WG_ENABLE_STATS
            void acquire(usize bytes) noexcept {
                ++m_counts.allocations;
                m_counts.current_bytes = bytes;
                if (bytes > m_counts.peak_bytes) {
                    m_counts.peak_bytes = bytes;
                }
            }

            void release(usize bytes) noexcept {
                ++m_counts.releases;
                m_counts.current_bytes = bytes;
            }

            void reset() noexcept {
                m_counts.releases      = m_counts.allocations;
                m_counts.current_bytes = 0;
            }

            void fail() noexcept { ++m_counts.failures; }
            AllocationCounters get() const noexcept { return m_counts; }

        private:
            AllocationCounters m_counts{};
#else
            void acquire(usize) noexcept {}
            void release(usize) noexcept {}
            void reset() noexcept {}
            void fail() noexcept {}
            AllocationCounters get() const noexcept { return {}; }
#endif
        };

    } // namespace detail

    /** @brief Backing and suballocation usage overlap. Never sum them. */
    struct AllocationStats {
        AllocationCounters backing;                    ///< System backing storage.
        u64                unexpected_allocations = 0; ///< Backing requests under a forbidden policy.
        usize              virtual_reserved       = 0; ///< Address space reserved by page providers.
        usize              virtual_committed      = 0; ///< Provisioned pages included in backing.
        AllocationCounters logical;                    ///< Logical suballocations, excluding backing charges.
    };

    /** @brief Independent counter samples. Exact at quiescence. */
#if WG_ENABLE_STATS
    [[nodiscard]] WG_ENGINE_API AllocationStats get_stats() noexcept;
#else
    [[nodiscard]] inline constexpr AllocationStats get_stats() noexcept {
        return {};
    }
#endif

} // namespace wmoge::memory
