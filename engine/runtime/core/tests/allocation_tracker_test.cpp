// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/allocation_stats.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <thread>

namespace wmoge {
    namespace {

        struct Capture {
            usize                    count = 0;
            memory::AllocationRecord last{};

            static void collect(void* context, const memory::AllocationRecord& record) noexcept {
                auto& capture = *static_cast<Capture*>(context);
                ++capture.count;
                capture.last = record;
            }
        };

        TEST(CoreTracking, PreservesBootstrapRecordsAndLateReleases) {
            const auto domain = memory::register_domain({.name = "tracker"});
            ASSERT_TRUE(domain);
            SystemAllocator allocator{domain.value()};
            const u64       start = memory::get_allocation_sequence();
            const auto      meta  = WG_ALLOC_META("bootstrap");
            void*           ptr   = allocator.allocate(17, 64, meta);
            Capture         capture;
            memory::initialize_tracking({&capture, Capture::collect});
            EXPECT_EQ(memory::report_leaks_since(start), static_cast<usize>(WG_ENABLE_MEMORY_TRACKING));
            EXPECT_EQ(capture.count, static_cast<usize>(WG_ENABLE_MEMORY_TRACKING));
#if WG_ENABLE_MEMORY_TRACKING
            EXPECT_EQ(capture.last.sequence, start + 1);
            EXPECT_EQ(capture.last.address, reinterpret_cast<uptr>(ptr));
            EXPECT_EQ(capture.last.allocator, reinterpret_cast<uptr>(&allocator));
            EXPECT_EQ(capture.last.domain, domain.value());
            EXPECT_EQ(capture.last.size, 17u);
            EXPECT_EQ(capture.last.alignment, 64u);
            EXPECT_EQ(capture.last.meta.label, "bootstrap");
            EXPECT_EQ(capture.last.meta.location.line(), meta.location.line());
#else
            EXPECT_EQ(memory::get_allocation_sequence(), 0u);
#endif
            memory::shutdown_tracking();
            allocator.deallocate(ptr);
            EXPECT_EQ(memory::report_leaks(), 0u);
        }

        TEST(CoreTracking, CountsBackingRequestsAndFailuresSeparately) {
            SystemAllocator allocator;
            const auto      before   = memory::get_stats().backing;
            const auto      meta     = WG_ALLOC_META("statistics");
            void*           a        = allocator.allocate(11, meta);
            void*           b        = allocator.allocate(37, 256, meta);
            const auto      sequence = memory::get_allocation_sequence();
            EXPECT_EQ(allocator.try_allocate((std::numeric_limits<usize>::max)(), meta), nullptr);
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
            const auto during = memory::get_stats();
            EXPECT_EQ(during.logical.current_bytes, 0u);
            EXPECT_EQ(during.backing.current_bytes, before.current_bytes + 48u * WG_ENABLE_STATS);
            EXPECT_GE(during.backing.peak_bytes, during.backing.current_bytes);
            EXPECT_EQ(during.backing.allocations, before.allocations + 2u * WG_ENABLE_STATS);
            EXPECT_EQ(during.backing.failures, before.failures + WG_ENABLE_STATS);
            allocator.deallocate(b);
            allocator.deallocate(a);
            const auto after = memory::get_stats().backing;
            EXPECT_EQ(after.current_bytes, before.current_bytes);
            EXPECT_EQ(after.releases, before.releases + 2u * WG_ENABLE_STATS);
            EXPECT_EQ(after.peak_bytes, during.backing.peak_bytes);
        }

#if WG_ENABLE_MEMORY_TRACKING
        TEST(CoreTracking, ReportsOnlyNewerSurvivorsAcrossThreads) {
            SystemAllocator allocator;
            Capture         capture;
            memory::initialize_tracking({&capture, Capture::collect});
            const auto  meta       = WG_ALLOC_META("checkpoint");
            void*       older      = allocator.allocate(1, meta);
            const auto  checkpoint = memory::get_allocation_sequence();
            void*       released   = allocator.allocate(2, meta);
            std::thread worker([&] { allocator.deallocate(released); });
            worker.join();
            void* newer = allocator.allocate(2, meta);
            EXPECT_EQ(memory::report_leaks_since(checkpoint), 1u);
            EXPECT_EQ(capture.count, 1u);
            EXPECT_EQ(capture.last.sequence, checkpoint + 2);
            EXPECT_EQ(capture.last.address, reinterpret_cast<uptr>(newer));
            EXPECT_EQ(memory::report_leaks_since(capture.last.sequence), 0u);
            EXPECT_EQ(memory::report_leaks(), 2u);
            allocator.deallocate(older);
            allocator.deallocate(newer);
            EXPECT_EQ(memory::report_leaks(), 0u);
            memory::shutdown_tracking();
        }

        TEST(CoreTracking, EnumeratesMultipleBatchesAfterOutOfOrderReleases) {
            constexpr usize COUNT = 2048;
            SystemAllocator allocator;
            void*           pointers[COUNT];
            const auto      start = memory::get_allocation_sequence();
            for (auto& ptr : pointers) {
                ptr = allocator.allocate(1, WG_ALLOC_META("batch"));
            }
            for (usize i = 0; i < COUNT; i += 2) {
                allocator.deallocate(pointers[i]);
            }
            bool seen[COUNT]{};

            struct Visitor {
                u64   start;
                bool* seen;
                bool  valid;
            };

            Visitor visitor{start, seen, true};
            memory::initialize_tracking({&visitor, [](void* context, const memory::AllocationRecord& record) noexcept {
                                             auto&      state = *static_cast<Visitor*>(context);
                                             const auto index = record.sequence - state.start - 1;
                                             if (index >= COUNT || state.seen[index]) {
                                                 state.valid = false;
                                                 return;
                                             }
                                             state.seen[index] = true;
                                         }});
            EXPECT_EQ(memory::report_leaks_since(start), COUNT / 2);
            EXPECT_TRUE(visitor.valid);
            for (usize i = 0; i < COUNT; i += 2) {
                EXPECT_FALSE(seen[i]);
                EXPECT_TRUE(seen[i + 1]);
                allocator.deallocate(pointers[i + 1]);
            }
            EXPECT_EQ(memory::report_leaks(), 0u);
            memory::shutdown_tracking();
        }
#endif

    } // namespace
} // namespace wmoge
