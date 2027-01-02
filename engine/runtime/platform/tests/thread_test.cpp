// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/thread.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>

namespace wmoge::platform {
    namespace {

        void record_thread(void* context) {
            static_cast<std::atomic<u64>*>(context)->store(get_current_thread_id());
        }

        TEST(PlatformThread, RunsOnceAndCanRestart) {
            std::atomic<u64> id{0};
            Thread           thread;
            EXPECT_FALSE(thread.is_joinable());
            for (const ThreadPriority priority :
                 {ThreadPriority::Low, ThreadPriority::Normal, ThreadPriority::High, ThreadPriority::Realtime}) {
                id = 0;
                ASSERT_TRUE(thread.start({
                    .name     = "a thread with a name beyond native limits",
                    .priority = priority,
                    .function = &record_thread,
                    .context  = &id,
                }));
                EXPECT_TRUE(thread.is_joinable());
                thread.join();
                EXPECT_FALSE(thread.is_joinable());
                EXPECT_NE(id.load(), 0);
                EXPECT_NE(id.load(), get_current_thread_id());
            }
        }

        /** @brief Touches a stack range that only a sufficiently large stack can hold. */
        template<usize Size>
        void use_stack(void*) {
            volatile char data[Size];
            for (usize i = Size; i > 0; i -= 1024) {
                data[i - 1] = 1;
            }
        }

        TEST(PlatformThread, ProvidesTheRequestedStack) {
            Thread thread;
            ASSERT_TRUE(thread.start({.name = "minimum", .stack_size = 1, .function = &use_stack<1024>}));
            thread.join();
            ASSERT_TRUE(thread.start({.name = "default", .function = &use_stack<900 * 1024>}));
            thread.join();
            constexpr usize LARGE_STACK = 8 * 1024 * 1024;
            ASSERT_TRUE(thread.start({
                .name       = "large",
                .stack_size = LARGE_STACK,
                .function   = &use_stack<LARGE_STACK - 128 * 1024>,
            }));
            thread.join();
        }

        void do_nothing(void*) {}

        void destroy_unjoined() {
            Thread thread;
            static_cast<void>(thread.start({.name = "unjoined", .function = &do_nothing}));
        }

        TEST(PlatformThreadDeathTest, RequiresOneJoin) {
            EXPECT_EXIT(destroy_unjoined(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(Thread{}.join(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

    } // namespace
} // namespace wmoge::platform
