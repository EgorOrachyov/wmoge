// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/execution_context.hpp>
#include <wmoge/core/memory/linear_allocator.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/memory/pool_allocator.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <thread>

namespace wmoge {

    namespace {

        TEST(CoreStorage, RestoresExecutionContextAcrossNestedScopes) {
            SystemAllocator allocator;
            const auto      before = memory::get_stats().unexpected_allocations;
            auto work = [&] { allocator.deallocate(allocator.allocate(1, WG_ALLOC_META("explicit context"))); };
            {
                ExecutionScope frame({.allow_heap_allocation = false, .allow_blocking_io = false});
                EXPECT_EQ(get_execution_context().allow_blocking_io, bool(WG_BUILD_SHIPPING));
                {
                    ExecutionScope streaming({.allow_blocking_io = false});
                    EXPECT_TRUE(get_execution_context().allow_heap_allocation);
                    EXPECT_EQ(get_execution_context().allow_blocking_io, bool(WG_BUILD_SHIPPING));
                    work();
                }

                std::thread other([&] {
                    EXPECT_TRUE(get_execution_context().allow_blocking_io);
                    work();
                });
                other.join();
                work();
            }

            work();
            EXPECT_TRUE(get_execution_context().allow_blocking_io);
            EXPECT_EQ(memory::get_stats().unexpected_allocations, before + WG_ENABLE_NON_RETAIL);
        }

        TEST(CoreStorage, ChecksProductsAndRawLifetime) {
            SystemAllocator allocator;
            const auto      meta = WG_ALLOC_META("storage");
            EXPECT_EQ(try_allocate_storage<u64>(allocator, (std::numeric_limits<usize>::max)(), meta), nullptr);
            auto* ptr = allocate_storage<int>(allocator, 3, meta);
            for (int i = 0; i < 3; ++i) {
                std::construct_at(ptr + i, i);
            }

            EXPECT_EQ(ptr[2], 2);
            std::destroy_n(ptr, 3);
            allocator.deallocate(ptr);
        }

        TEST(CoreStorage, LinearAndPoolRespectBorrowedExtent) {
            alignas(64) byte bytes[257];
            MemoryBlock      storage{bytes + 1, 256};
            {
                LinearAllocator linear(storage);
                EXPECT_EQ(linear.allocate(8, 64), bytes + 64);
                EXPECT_EQ(linear.used(), 71u);
                EXPECT_EQ(linear.try_allocate(200), nullptr);
                EXPECT_EQ(linear.used(), 71u);
                linear.reset();
                EXPECT_EQ(linear.remaining(), 256u);
            }

            PoolAllocator pool({storage, 9, 64});
            EXPECT_EQ(pool.capacity(), 3u);
            auto* a = pool.allocate();
            auto* b = pool.allocate();
            auto* c = pool.allocate();
            EXPECT_TRUE(is_aligned(a, 64));
            EXPECT_EQ(pool.try_allocate(), nullptr);
            pool.deallocate(b);
            EXPECT_EQ(pool.allocate(), b);
            pool.deallocate(c);
            pool.deallocate(a);
            pool.deallocate(b);
            EXPECT_EQ(pool.used(), 0u);
        }

        TEST(CorePages, ReservesAndChargesOnlyProvisionedStorage) {
            constexpr usize PAGE = 65536;
            const auto      id   = memory::register_domain({.name = "pages", .budget = {0, PAGE * 2}});
            ASSERT_TRUE(id);
            const auto    before = memory::get_stats();
            PageAllocator pages;
            EXPECT_FALSE(pages.initialize({PAGE, 64, 3, 3, id.value()}));
            EXPECT_EQ(memory::get_stats().virtual_reserved, before.virtual_reserved);
            EXPECT_EQ(memory::get_stats().backing.failures, before.backing.failures + WG_ENABLE_STATS);
            ASSERT_TRUE(pages.initialize({PAGE, 64, 1, 3, id.value()}));
            auto page = pages.acquire();
            EXPECT_TRUE(pages.try_acquire().empty());
            EXPECT_FALSE(pages.provision(2));
            EXPECT_EQ(memory::get_stats().backing.failures, before.backing.failures + 2 * WG_ENABLE_STATS);
            EXPECT_EQ(pages.capacity(), 1u);
            {
                ExecutionScope frame({.allow_heap_allocation = false});
                ASSERT_TRUE(pages.provision(1));
            }

            EXPECT_EQ(
                memory::get_stats().unexpected_allocations,
                before.unexpected_allocations + WG_ENABLE_NON_RETAIL * WG_ENABLE_STATS
            );
            EXPECT_EQ(pages.available(), 1u);
            EXPECT_EQ(memory::get_stats().virtual_committed, before.virtual_committed + 2 * PAGE * WG_ENABLE_STATS);
            EXPECT_EQ(memory::get_domain_stats(id.value()).current_bytes, 2 * PAGE * WG_ENABLE_STATS);
            std::thread other([&] { pages.release(page); });
            other.join();
            pages.shutdown();
            EXPECT_EQ(memory::get_stats().backing.current_bytes, before.backing.current_bytes);
        }

        TEST(CorePages, ScratchNeverProvisionsOrMoves) {
            PageAllocator pages;
            ASSERT_TRUE(pages.initialize({65536, 64, 2, 4}));
            ScratchAllocator scratch(pages);
            EXPECT_EQ(scratch.try_allocate(65536), nullptr);
            EXPECT_EQ(pages.used(), 0u);
            auto* ptr      = static_cast<byte*>(scratch.allocate(60000, 64));
            ptr[0]         = byte{45};
            const auto seq = memory::get_allocation_sequence();
            EXPECT_TRUE(scratch.try_allocate(60000));
            EXPECT_EQ(scratch.try_allocate(60000), nullptr);
            EXPECT_EQ(scratch.page_count(), 2u);
            EXPECT_EQ(ptr[0], byte{45});
            EXPECT_EQ(memory::get_allocation_sequence(), seq);
            scratch.reset();
            EXPECT_EQ(pages.used(), 0u);
            EXPECT_EQ(scratch.used(), 0u);
        }

        TEST(CorePages, ReportsOneRecordPerReservation) {
            PageAllocator pages;
            const auto    start = memory::get_allocation_sequence();
            ASSERT_TRUE(pages.initialize({65536, 64, 0, 3}));
            ASSERT_TRUE(pages.provision(2));
            memory::AllocationRecord record{};
            memory::initialize_tracking({&record, [](void* context, const memory::AllocationRecord& r) noexcept {
                                             *static_cast<memory::AllocationRecord*>(context) = r;
                                         }});
            EXPECT_EQ(memory::report_leaks_since(start), static_cast<usize>(WG_ENABLE_MEMORY_TRACKING));
            EXPECT_EQ(record.reserved, 196608u * WG_ENABLE_MEMORY_TRACKING);
            EXPECT_EQ(record.size, 131072u * WG_ENABLE_MEMORY_TRACKING);
            pages.shutdown();
            EXPECT_EQ(memory::report_leaks_since(start), 0u);
            memory::shutdown_tracking();
        }

    } // namespace

} // namespace wmoge
