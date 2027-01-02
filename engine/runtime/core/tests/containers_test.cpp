// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/array_buffer.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/containers/fixed_pool.hpp>
#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/containers/hash_set.hpp>
#include <wmoge/core/containers/pool.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

namespace wmoge {

    namespace {

        struct Value {
            int& live;

            explicit Value(int& count)
                : live(count) {
                ++live;
            }

            Value(Value&& other) noexcept
                : live(other.live) {
                ++live;
            }

            ~Value() { --live; }
        };

        class FaultAllocator final : public Allocator {
        public:
            usize calls   = 0;
            usize fail_at = 0;
            usize live    = 0;

        private:
            void* try_allocate_impl(usize n, usize alignment, AllocationMeta meta) noexcept override {
                if (++calls == fail_at) {
                    return nullptr;
                }

                auto* ptr = m_heap.try_allocate(n, alignment, meta);
                if (ptr) {
                    ++live;
                }

                return ptr;
            }

            void deallocate_impl(void* ptr) noexcept override {
                --live;
                m_heap.deallocate(ptr);
            }

            SystemAllocator m_heap;
        };

        TEST(CoreArrays, OwnsOnlyLiveElements) {
            int live = 0;
            {
                FixedArray<Value, 2> a;
                a.emplace_back(live);
                auto b = std::move(a);
                EXPECT_TRUE(a.empty());
                b.emplace_back(live);
                EXPECT_EQ(b.try_emplace_back(live), nullptr);
                EXPECT_EQ(live, 2);
                alignas(Value) byte storage[sizeof(Value) + 1];
                ArrayBuffer<Value>  view({storage, sizeof(storage)});
                view.emplace_back(live);
                auto dest = std::move(view);
                EXPECT_EQ(dest.capacity(), 1u);
                EXPECT_EQ(view.capacity(), 0u);
                EXPECT_EQ(live, 3);
            }

            EXPECT_EQ(live, 0);
        }

        TEST(CoreArrays, PreservesStateOnFailure) {
            FaultAllocator alloc;
            Array<int>     a(alloc);
            const auto     meta = WG_ALLOC_META("array");
            a.reserve(3, meta);
            a.push_back(1);
            a.push_back(2);
            EXPECT_FALSE(a.try_append(a.as_span()));
            EXPECT_EQ(a.size(), 2u);
            auto* ptr     = a.data();
            alloc.fail_at = alloc.calls + 1;
            EXPECT_FALSE(a.try_reserve(6, meta));
            EXPECT_EQ(ptr, a.data());
            a.reserve(5, meta);
            a.resize(4);
            EXPECT_EQ(a.back(), 0);
            a.remove_at(0);
            EXPECT_EQ(a.front(), 2);
            a.remove_swap(0);
            EXPECT_EQ(a.front(), 0);
            a.release();
            EXPECT_EQ(alloc.live, 0u);
        }

        struct Collision {
            usize operator()(int) const noexcept { return 0; }
        };

        TEST(CoreHash, PreservesBothBuffersOnFailure) {
            FaultAllocator               alloc;
            const auto                   meta = WG_ALLOC_META("hash");
            HashMap<int, int, Collision> map(alloc);
            EXPECT_TRUE(map.empty());
            EXPECT_EQ(alloc.calls, 0u);
            map.reserve(32, meta);
            const auto calls = alloc.calls;
            for (int i = 0; i < 32; ++i) {
                EXPECT_TRUE(map.insert(i, i).inserted);
            }

            EXPECT_EQ(calls, alloc.calls);
            EXPECT_FALSE(map.insert(1, 10).inserted);
            EXPECT_EQ(map.get(1), 1);
            EXPECT_FALSE(map.insert_or_assign(1, 20).inserted);
            EXPECT_EQ(map.get(1), 20);
            EXPECT_EQ(map.try_insert(32, 1).value, nullptr);
            auto* address = map.find(1);
            for (usize i = 1; i <= 2; ++i) {
                alloc.fail_at = alloc.calls + i;
                EXPECT_FALSE(map.try_reserve(2048, meta));
                EXPECT_EQ(map.find(1), address);
                EXPECT_EQ(alloc.live, 2u);
                EXPECT_EQ(map.capacity(), 32u);
            }

            auto moved = std::move(map);
            moved.reserve(1024, meta);
            const auto reserved = alloc.calls;
            for (int i = 32; i < 1024; ++i) {
                moved.emplace(i, i);
            }

            for (int i = 0; i < 1024; ++i) {
                EXPECT_TRUE(moved.contains(i));
            }

            EXPECT_EQ(reserved, alloc.calls);
            EXPECT_TRUE(moved.remove(7));
            moved.clear();
            EXPECT_EQ(alloc.live, 2u);
            moved.release();
            EXPECT_EQ(alloc.live, 0u);
        }

        TEST(CoreHash, SetRejectsOverflowAndPreservesDuplicates) {
            FaultAllocator          alloc;
            HashSet<int, Collision> set(alloc);
            set.reserve(256, WG_ALLOC_META("set"));
            const auto calls = alloc.calls;
            for (int i = 0; i < 256; ++i) {
                EXPECT_TRUE(set.insert(i));
            }

            EXPECT_FALSE(set.insert(5));
            EXPECT_EQ(set.try_insert(257).status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(calls, alloc.calls);
            EXPECT_TRUE(set.remove(0));
            EXPECT_TRUE(set.insert(257));
            EXPECT_EQ(*set.find(257), 257);
        }

        struct Tag {};

        TEST(CorePoolDeathTest, RejectsStaleAndOutOfBoundsAccess) {
            FixedPool<int, 1> pool;
            auto              h = pool.emplace(1);
            pool.destroy(h);
            EXPECT_EXIT(static_cast<void>(pool.get(h)), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            FixedArray<int, 1> empty;
            EXPECT_EXIT(static_cast<void>(empty[0]), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CorePool, ReusesSlotsInOrder) {
            FixedPool<int, 2, Tag> pool;
            auto                   a = pool.emplace(1);
            auto                   b = pool.emplace(2);
            EXPECT_FALSE(pool.try_emplace(3));
            auto* addr = pool.find(b);
            pool.destroy(b);
            pool.destroy(a);
            auto c = pool.emplace(3);
            EXPECT_EQ(pool.find(c), addr);
            EXPECT_FALSE(pool.is_valid(b));
            EXPECT_FALSE(pool.is_valid(a));
            pool.clear();
            EXPECT_FALSE(pool.find(c));
            EXPECT_EQ(pool.available(), 2u);
        }

        TEST(CorePool, GrowthPreservesAddressesAndRollsBackPages) {
            SystemAllocator allocator;
            PageAllocator   pages;
            ASSERT_TRUE(pages.initialize({65536, 64, 2, 3}));
            Pool<int, Tag> pool(pages, allocator);
            const auto     meta = WG_ALLOC_META("pool");
            pool.reserve(1, meta);
            const auto  per = pool.capacity();
            const auto  h   = pool.emplace(73);
            const auto* ptr = pool.find(h);
            EXPECT_FALSE(pool.try_reserve(3 * per, meta));
            EXPECT_EQ(pages.available(), 1u);
            ASSERT_TRUE(pages.provision(1));
            pool.reserve(3 * per, meta);
            EXPECT_EQ(pool.find(h), ptr);
            EXPECT_EQ(pool.get(h), 73);
            pool.for_each([](Handle<Tag>, int& value) { ++value; });
            EXPECT_EQ(pool.get(h), 74);
        }

    } // namespace

} // namespace wmoge
