// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <thread>

namespace wmoge {
    namespace {

        TEST(CoreDomains, InvalidRegistrationsDoNotConsumeIds) {
            const auto first = memory::register_domain({.name = "first"});
            ASSERT_TRUE(first);
            EXPECT_EQ(memory::register_domain({}).status(), StatusCode::InvalidArgument);
            EXPECT_EQ(
                memory::register_domain({.name = "unknown", .parent = first.value() + 1}).status(),
                StatusCode::InvalidArgument
            );
            EXPECT_EQ(
                memory::register_domain({.name = "invalid", .budget = {2, 1}}).status(),
                StatusCode::InvalidArgument
            );
            const auto next = memory::register_domain({.name = "next"});
            ASSERT_TRUE(next);
            EXPECT_EQ(next.value(), first.value() + 1);
        }

        TEST(CoreDomains, ChargesRequestedBytesOnceAcrossAncestors) {
            const auto parent = memory::register_domain({.name = "assets", .budget = {60, 100}});
            ASSERT_TRUE(parent);
            const auto child =
                memory::register_domain({.name = "textures", .parent = parent.value(), .budget = {0, 80}});
            ASSERT_TRUE(child);
            const auto sibling = memory::register_domain({.name = "meshes", .parent = parent.value()});
            ASSERT_TRUE(sibling);
            SystemAllocator textures{child.value()};
            SystemAllocator meshes{sibling.value()};
            const auto      root = memory::get_domain_stats(0);
            const auto      meta = WG_ALLOC_META("domain");
            void*           a    = textures.allocate(60, 4096, meta);
            EXPECT_EQ(textures.try_allocate(21, meta), nullptr);
            EXPECT_EQ(meshes.try_allocate(41, meta), nullptr);
            void* b = meshes.allocate(40, meta);
            EXPECT_EQ(textures.try_allocate(1, meta), nullptr);
            EXPECT_EQ(memory::get_domain_stats(0).current_bytes, root.current_bytes + 100u * WG_ENABLE_STATS);
            EXPECT_EQ(memory::get_domain_stats(child.value()).current_bytes, 60u * WG_ENABLE_STATS);
            EXPECT_EQ(memory::get_domain_stats(sibling.value()).current_bytes, 40u * WG_ENABLE_STATS);
            meshes.deallocate(b);
            b = meshes.allocate(40, meta);
            textures.deallocate(a);
            meshes.deallocate(b);
            const auto stats = memory::get_domain_stats(parent.value());
            EXPECT_EQ(stats.current_bytes, 0u);
            EXPECT_EQ(stats.peak_bytes, 100u * WG_ENABLE_STATS);
            EXPECT_EQ(stats.allocation_count, 3u * WG_ENABLE_STATS);
            EXPECT_EQ(memory::get_domain_stats(0).current_bytes, root.current_bytes);
        }

        TEST(CoreDomains, EnforcesSharedParentLimitDuringConcurrentAdmission) {
            const auto parent = memory::register_domain({.name = "concurrent", .budget = {0, 96}});
            ASSERT_TRUE(parent);
            const auto left  = memory::register_domain({.name = "left", .parent = parent.value()});
            const auto right = memory::register_domain({.name = "right", .parent = parent.value()});
            ASSERT_TRUE(left);
            ASSERT_TRUE(right);
            SystemAllocator   a{left.value()};
            SystemAllocator   b{right.value()};
            std::atomic<bool> start{false};
            constexpr usize   COUNT = 8;
            std::thread       workers[COUNT];
            void*             results[COUNT]{};
            for (usize i = 0; i < COUNT; ++i) {
                workers[i] = std::thread([&, i] {
                    start.wait(false);
                    results[i] = (i % 2 == 0 ? a : b).try_allocate(32, WG_ALLOC_META("contended"));
                });
            }
            start.store(true);
            start.notify_all();
            for (auto& worker : workers) {
                worker.join();
            }
            usize successes = 0;
            for (usize i = 0; i < COUNT; ++i) {
                if (results[i]) {
                    ++successes;
                    (i % 2 == 0 ? a : b).deallocate(results[i]);
                }
            }
            EXPECT_EQ(successes, 3u);
            void* all = b.allocate(96, WG_ALLOC_META("reclaimed"));
            b.deallocate(all);
            EXPECT_EQ(memory::get_domain_stats(parent.value()).current_bytes, 0u);
        }

        TEST(CoreDomainDeathTest, RequiredAllocationEnforcesHardLimit) {
            const auto domain = memory::register_domain({.name = "required", .budget = {0, 1}});
            ASSERT_TRUE(domain);
            SystemAllocator allocator{domain.value()};
            EXPECT_EXIT(
                static_cast<void>(allocator.allocate(2, WG_ALLOC_META("over limit"))),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
        }

    } // namespace
} // namespace wmoge
