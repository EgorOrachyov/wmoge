// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/assert.hpp>
#include <wmoge/core/string_view.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace wmoge {
    namespace {
        TEST(CoreAssert, EvaluatesOnlyActiveConditionsAndMessages) {
            int assertions = 0;
            int checks     = 0;
            int messages   = 0;
            WG_ASSERT(++assertions == 1, (++messages, "Unexpected assertion"));
            WG_VERIFY(++checks == 1, (++messages, "Unexpected verification"));
            EXPECT_TRUE(WG_ENSURE(++checks == 2, (++messages, "Unexpected ensure")));
            EXPECT_EQ(assertions, WG_ENABLE_ASSERTS);
            EXPECT_EQ(checks, 2);
            EXPECT_EQ(messages, 0);
        }

        TEST(CoreAssert, ReportsOncePerSiteAndAlwaysReturnsCondition) {
            int checks   = 0;
            int messages = 0;
            for (int i = 0; i < 4; ++i) {
                const bool ok = WG_ENSURE(++checks % 2 == 0, (++messages, "First ensure site"));
                EXPECT_EQ(ok, i % 2 == 1);
                EXPECT_FALSE(WG_ENSURE(false, (++messages, "Second ensure site")));
            }
            EXPECT_EQ(checks, 4);
            EXPECT_EQ(messages, 2 * WG_ENABLE_ASSERTS);
        }

        TEST(CoreAssert, HandlesLongBorrowedMessages) {
            char text[4096];
            for (char& c : text) {
                c = 'x';
            }
            EXPECT_FALSE(WG_ENSURE(false, (StringView{text, sizeof(text)})));
        }

        TEST(CoreAssertDeathTest, VerifiesInEveryBuild) {
            EXPECT_EXIT(WG_VERIFY(false), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CoreAssertDeathTest, FatalMacrosAlwaysTerminate) {
            EXPECT_EXIT(WG_PANIC("Unexpected panic"), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(WG_UNREACHABLE(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(WG_NOT_IMPLEMENTED(), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

#if WG_ENABLE_ASSERTS
        TEST(CoreAssertDeathTest, EnforcesAssertions) {
            EXPECT_EXIT(WG_ASSERT(false, "Failed invariant"), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CoreAssertDeathTest, RecursivePanicTerminatesBeforeSecondMessage) {
            const auto fail = [](auto& self, int depth) -> StringView {
                if (depth == 2) {
                    std::_Exit(42);
                }
                WG_PANIC(self(self, depth + 1));
            };
            EXPECT_EXIT(WG_PANIC(fail(fail, 1)), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CoreAssertDeathTest, ConcurrentPanicLetsFirstReportFinish) {
            static std::atomic<bool> claimed{false};
            const auto               describe = []() -> StringView {
                claimed.store(true);
                claimed.notify_one();
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (claimed.load()) {
                    std::_Exit(42);
                }
                return "First";
            };
            const auto fail_twice = [&] {
                std::thread first([&] { WG_PANIC(describe()); });
                claimed.wait(false);
                WG_PANIC("Second");
            };
            EXPECT_EXIT(fail_twice(), ::testing::ExitedWithCode(42), "");
        }
#else
        TEST(CoreAssertDeathTest, ShippingSkipsFatalMessages) {
            EXPECT_EXIT(WG_VERIFY(false, (std::_Exit(42), "Skipped")), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(WG_PANIC((std::_Exit(42), "Skipped")), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }
#endif
    } // namespace
} // namespace wmoge
