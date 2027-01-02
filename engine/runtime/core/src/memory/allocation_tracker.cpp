// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/allocation_tracker.hpp>

#include "emergency_internal.hpp"
#include "memory/allocation_tracker_internal.hpp"

#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/memory/allocation_stats.hpp>

#include <atomic>
#include <mutex>

namespace wmoge::memory {

    namespace {

#if WG_ENABLE_STATS
        struct Counters {
            std::atomic<usize> current{0};
            std::atomic<usize> peak{0};
            std::atomic<u64>   allocations{0};
            std::atomic<u64>   releases{0};
            std::atomic<u64>   failures{0};
        };

        constinit Counters           backing;
        constinit std::atomic<u64>   unexpected{0};
        constinit std::atomic<usize> reserved_bytes{0};
        constinit std::atomic<usize> committed_bytes{0};

        void add_backing_bytes(usize size) noexcept {
            const usize current = backing.current.fetch_add(size, std::memory_order_relaxed) + size;
            usize       peak    = backing.peak.load(std::memory_order_relaxed);
            while (peak < current && !backing.peak.compare_exchange_weak(peak, current, std::memory_order_relaxed)) {
            }
        }
#endif

#if WG_ENABLE_MEMORY_TRACKING
        using detail::AllocationHeader;

        struct Shard {
            std::mutex        mutex;
            AllocationHeader* head     = nullptr;
            u64               removals = 0;
        };

        constexpr usize            SHARD_COUNT = 32;
        constinit Shard            shards[SHARD_COUNT];
        constinit std::atomic<u64> sequence{0};
        constinit TrackingDesc     reporting{};

        Shard& shard_for(const AllocationHeader& header) noexcept {
            const uptr address = reinterpret_cast<uptr>(&header);
            return shards[((address >> 4) ^ (address >> 12) ^ (address >> 20)) % SHARD_COUNT];
        }

        AllocationRecord snapshot(const AllocationHeader& header) noexcept {
            return {
                .sequence  = header.sequence,
                .address   = header.reserved ? reinterpret_cast<uptr>(header.base)
                                             : reinterpret_cast<uptr>(&header) + sizeof(AllocationHeader),
                .allocator = reinterpret_cast<uptr>(header.owner),
                .size      = header.size,
                .alignment = header.alignment,
                .domain    = header.domain,
                .reserved  = header.reserved,
                .meta      = header.meta,
            };
        }

        void report(const AllocationRecord& record) noexcept {
            if (reporting.on_leak) {
                reporting.on_leak(reporting.context, record);
                return;
            }

            wmoge::detail::EmergencyMessage text;
            text.append("WMOGE live allocation #");
            text.number(record.sequence);
            text.append(" address=0x");
            text.number(record.address, 16);
            text.append(" bytes=");
            text.number(record.size);
            if (record.reserved) {
                text.append(" reserved=");
                text.number(record.reserved);
            }

            text.append(" alignment=");
            text.number(record.alignment);
            text.append(" allocator=0x");
            text.number(record.allocator, 16);
            text.append(" domain=");
            text.number(record.domain);
            text.append(" ");
            text.append(record.meta.location.file_name());
            text.append(":");
            text.number(record.meta.location.line());
            text.append(" ");
            text.append(record.meta.label);
            text.write();
        }

        usize report_shard(Shard& shard, u64 since, u64 through) noexcept {
            constexpr usize   BATCH_SIZE = 16;
            AllocationRecord  batch[BATCH_SIZE];
            usize             total    = 0;
            AllocationHeader* cursor   = nullptr;
            u64               removals = 0;
            bool              more     = false;
            do {
                usize count = 0;
                {
                    const std::lock_guard lock(shard.mutex);
                    // Inserts only prepend. After a removal resume by sequence, never by a stale link.
                    if (!more || removals != shard.removals) {
                        cursor   = shard.head;
                        removals = shard.removals;
                    }

                    while (cursor && count < BATCH_SIZE) {
                        if (cursor->sequence <= since) {
                            cursor = nullptr;
                            break;
                        }

                        if (cursor->sequence <= through) {
                            batch[count++] = snapshot(*cursor);
                        }

                        cursor = cursor->next;
                    }

                    more = cursor != nullptr;
                }

                for (usize i = 0; i < count; ++i) {
                    report(batch[i]);
                }

                total += count;
                if (count < BATCH_SIZE) {
                    break;
                }

                through = batch[count - 1].sequence - 1;
            } while (more && through > since);
            return total;
        }
#endif

#if WG_ENABLE_NON_RETAIL
        void check_execution_context([[maybe_unused]] const detail::AllocationHeader& header) noexcept {
            if (get_execution_context().allow_heap_allocation) {
                return;
            }

    #if WG_ENABLE_STATS
            unexpected.fetch_add(1, std::memory_order_relaxed);
    #endif
            wmoge::detail::EmergencyMessage text;
            text.append("WMOGE unexpected backing allocation");
    #if WG_ENABLE_MEMORY_TRACKING
            text.append(" ");
            text.append(header.meta.label);
    #endif
            text.write();
        }
#endif

    } // namespace

#if WG_ENABLE_MEMORY_TRACKING || WG_ENABLE_STATS
    void detail::record_allocation(AllocationHeader& header) noexcept {
    #if WG_ENABLE_NON_RETAIL
        check_execution_context(header);
    #endif
    #if WG_ENABLE_MEMORY_TRACKING
        {
            auto&                 shard = shard_for(header);
            const std::lock_guard lock(shard.mutex);
            header.sequence = sequence.fetch_add(1, std::memory_order_relaxed) + 1;
            header.next     = shard.head;
            if (shard.head) {
                shard.head->previous = &header;
            }

            shard.head = &header;
        }
    #endif
    #if WG_ENABLE_STATS
        if (header.reserved) {
            reserved_bytes.fetch_add(header.reserved, std::memory_order_relaxed);
        }
        add_backing_bytes(header.size);

        backing.allocations.fetch_add(1, std::memory_order_relaxed);
    #endif
    }

    void detail::record_commit(AllocationHeader& header, usize size) noexcept {
    #if WG_ENABLE_NON_RETAIL
        check_execution_context(header);
    #endif
    #if WG_ENABLE_MEMORY_TRACKING
        const std::lock_guard lock(shard_for(header).mutex);
    #endif
        header.size += size;
    #if WG_ENABLE_STATS
        committed_bytes.fetch_add(size, std::memory_order_relaxed);
        add_backing_bytes(size);
    #endif
    }

    void detail::record_release(AllocationHeader& header) noexcept {
    #if WG_ENABLE_MEMORY_TRACKING
        {
            auto&                 shard = shard_for(header);
            const std::lock_guard lock(shard.mutex);
            if (header.previous) {
                header.previous->next = header.next;
            } else {
                shard.head = header.next;
            }

            if (header.next) {
                header.next->previous = header.previous;
            }
            ++shard.removals;
        }
    #endif
    #if WG_ENABLE_STATS
        if (header.reserved) {
            reserved_bytes.fetch_sub(header.reserved, std::memory_order_relaxed);
            committed_bytes.fetch_sub(header.size, std::memory_order_relaxed);
        }
        backing.current.fetch_sub(header.size, std::memory_order_relaxed);
        backing.releases.fetch_add(1, std::memory_order_relaxed);
    #endif
    }
#endif

#if WG_ENABLE_STATS
    void detail::record_failure() noexcept {
        backing.failures.fetch_add(1, std::memory_order_relaxed);
    }

    AllocationStats get_stats() noexcept {
        AllocationStats result{};
        result.backing.current_bytes  = backing.current.load(std::memory_order_relaxed);
        result.backing.peak_bytes     = backing.peak.load(std::memory_order_relaxed);
        result.backing.allocations    = backing.allocations.load(std::memory_order_relaxed);
        result.backing.releases       = backing.releases.load(std::memory_order_relaxed);
        result.backing.failures       = backing.failures.load(std::memory_order_relaxed);
        result.unexpected_allocations = unexpected.load(std::memory_order_relaxed);
        result.virtual_reserved       = reserved_bytes.load(std::memory_order_relaxed);
        result.virtual_committed      = committed_bytes.load(std::memory_order_relaxed);
        return result;
    }
#endif

#if WG_ENABLE_MEMORY_TRACKING
    void initialize_tracking(TrackingDesc desc) noexcept {
        reporting = desc;
    }

    void shutdown_tracking() noexcept {
        reporting = {};
    }

    u64 get_allocation_sequence() noexcept {
        return sequence.load(std::memory_order_relaxed);
    }

    usize report_leaks_since(u64 since) noexcept {
        const u64 through = get_allocation_sequence();
        usize     total   = 0;
        if (since < through) {
            for (auto& shard : shards) {
                total += report_shard(shard, since, through);
            }
        }

        return total;
    }

    usize report_leaks() noexcept {
        return report_leaks_since(0);
    }
#endif

} // namespace wmoge::memory
