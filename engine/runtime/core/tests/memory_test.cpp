// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/memory/memory_block.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <limits>
#include <thread>
#include <type_traits>

namespace wmoge {
    namespace {

        constexpr usize MAX_SIZE = (std::numeric_limits<usize>::max)();

        static_assert(MemoryBlock{}.empty() && MemoryBlock{}.subblock(0, 0).as_span().empty());
        static_assert(!std::is_copy_constructible_v<SystemAllocator> && !std::is_move_constructible_v<SystemAllocator>);
        static_assert(!std::is_copy_assignable_v<SystemAllocator> && !std::is_move_assignable_v<SystemAllocator>);
        static_assert(std::has_virtual_destructor_v<Allocator>);
#if !WG_ENABLE_MEMORY_TRACKING
        static_assert(std::is_empty_v<AllocationMeta>);
#endif

        TEST(CoreMemoryBlock, BorrowsWritableSubranges) {
            byte              bytes[8]{};
            const MemoryBlock block{bytes, sizeof(bytes)};
            EXPECT_TRUE(block);
            const auto part = block.subblock(2, 6);
            EXPECT_EQ(part.as_span().size(), 6u);
            part.as_span()[5] = byte{42};
            EXPECT_EQ(bytes[7], byte{42});
            const auto end = part.subblock(6, 0);
            EXPECT_FALSE(end);
            EXPECT_EQ(end.data, bytes + 8);
        }

        TEST(CoreMemoryDeathTest, RejectsInvalidBlocksAndRanges) {
            byte              bytes[4]{};
            const MemoryBlock block{bytes, sizeof(bytes)};
            const MemoryBlock invalid{nullptr, 1};
            EXPECT_EXIT(static_cast<void>(invalid.as_span()), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(static_cast<void>(block.subblock(MAX_SIZE, 1)), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(static_cast<void>(block.subblock(1, MAX_SIZE)), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        class ExhaustedAllocator final : public Allocator {
        public:
            usize          attempts = 0;
            usize          releases = 0;
            AllocationMeta last_meta{};

        private:
            void* try_allocate_impl(usize, usize, AllocationMeta meta) noexcept override {
                ++attempts;
                last_meta = meta;
                return nullptr;
            }

            void deallocate_impl(void*) noexcept override { ++releases; }
        };

        TEST(CoreAllocator, ForwardsMetadataWithoutRetryOrFallback) {
            ExhaustedAllocator allocator;
            int                labels = 0;
            const auto         meta   = WG_ALLOC_META((++labels, "original label"));
            EXPECT_EQ(allocator.try_allocate(1, meta), nullptr);
            EXPECT_EQ(allocator.attempts, 1u);
            allocator.deallocate(nullptr);
            EXPECT_EQ(allocator.releases, 0u);
            EXPECT_EQ(labels, WG_ENABLE_MEMORY_TRACKING);
#if WG_ENABLE_MEMORY_TRACKING
            EXPECT_EQ(allocator.last_meta.label, "original label");
            EXPECT_EQ(allocator.last_meta.location.line(), meta.location.line());
            EXPECT_NE(meta.location.line(), 0u);
#endif
        }

        TEST(CoreMemoryDeathTest, EnforcesPreconditionsAndRequiredAllocation) {
            ExhaustedAllocator allocator;
            const auto         meta = WG_ALLOC_META("invalid");
            EXPECT_EXIT(
                static_cast<void>(allocator.try_allocate(0, meta)),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            EXPECT_EXIT(
                static_cast<void>(allocator.try_allocate(1, 0, meta)),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            EXPECT_EXIT(
                static_cast<void>(allocator.try_allocate(1, 3, meta)),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            EXPECT_EXIT(static_cast<void>(allocator.allocate(1, meta)), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CoreSystemAllocator, ProvidesAlignedWritableStorage) {
            SystemAllocator system;
            EXPECT_EQ(system.get_domain(), 0u);
            Allocator& allocator = system;
            void*      first     = allocator.allocate(1, WG_ALLOC_META("default"));
            EXPECT_TRUE(is_aligned(first, alignof(std::max_align_t)));
            for (usize alignment = 1; alignment <= 65536; alignment *= 2) {
                auto* ptr = static_cast<byte*>(allocator.allocate(37, alignment, WG_ALLOC_META("aligned")));
                EXPECT_TRUE(is_aligned(ptr, alignment));
                EXPECT_NE(ptr, first);
                ptr[0]  = byte{1};
                ptr[36] = byte{2};
                EXPECT_EQ(ptr[0], byte{1});
                EXPECT_EQ(ptr[36], byte{2});
                allocator.deallocate(ptr);
            }
            allocator.deallocate(first);
        }

        TEST(CoreSystemAllocator, RejectsUnrepresentableExtentsAndRemainsUsable) {
            SystemAllocator allocator;
            const auto      meta = WG_ALLOC_META("overflow");
            EXPECT_EQ(allocator.try_allocate(MAX_SIZE, meta), nullptr);
            EXPECT_EQ(allocator.try_allocate(MAX_SIZE - 256, 4096, meta), nullptr);
            EXPECT_EQ(allocator.try_allocate(1, usize{1} << 63, meta), nullptr);
            void* ptr = allocator.try_allocate(1, meta);
            ASSERT_NE(ptr, nullptr);
            allocator.deallocate(ptr);
        }

        TEST(CoreSystemAllocator, SupportsCrossThreadRelease) {
            const auto domain = memory::register_domain({.name = "producer"});
            ASSERT_TRUE(domain);
            SystemAllocator allocator{domain.value()};
            EXPECT_EQ(allocator.get_domain(), domain.value());
            void*       ptr = allocator.allocate(32, WG_ALLOC_META("producer"));
            std::thread consumer([&allocator, ptr] { allocator.deallocate(ptr); });
            consumer.join();
        }

#if WG_ENABLE_MEMORY_TRACKING
        TEST(CoreMemoryDeathTest, RejectsWrongOwner) {
            SystemAllocator owner;
            SystemAllocator other;
            void*           ptr = owner.allocate(1, WG_ALLOC_META("owner"));
            EXPECT_EXIT(other.deallocate(ptr), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            owner.deallocate(ptr);
        }
#endif

    } // namespace
} // namespace wmoge
