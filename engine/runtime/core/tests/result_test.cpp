// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/result.hpp>
#include <wmoge/core/try.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <type_traits>
#include <utility>

namespace wmoge {
    namespace {
        template<typename T>
        concept CanReturn = requires { typename Result<T>; };

        static_assert(!CanReturn<void> && !CanReturn<int&> && !CanReturn<Result<int>>);
        static_assert(!CanReturn<Status> && !CanReturn<const StatusCode> && !CanReturn<const Result<int>>);
        static_assert(!std::is_default_constructible_v<Result<int>>);
        static_assert(!std::is_convertible_v<int, Status> && !std::is_convertible_v<Status, bool>);
        static_assert(!std::is_convertible_v<Result<int>, Status> && !std::is_convertible_v<Result<int>, bool>);
        static_assert(std::is_same_v<decltype(std::declval<Result<int>&>().value()), int&>);
        static_assert(std::is_same_v<decltype(std::declval<const Result<int>&>().value()), const int&>);
        static_assert(std::is_same_v<decltype(std::declval<Result<int>>().value()), int&&>);
        static_assert(std::is_same_v<decltype(std::declval<const Result<int>>().value()), const int&&>);

        constexpr Status validate(StatusCode code) {
            WG_TRY(code);
            return StatusCode::Ok;
        }

        static_assert(Status{} == StatusCode::Ok && Status{}.is_ok());
        static_assert(validate(StatusCode::Overflow).get_code() == StatusCode::Overflow);
        static_assert(Result<int>{42}.value() == 42);
        static_assert(Result<int>{StatusCode::OutOfMemory}.is_error());

        TEST(CoreStatus, NamesKnownAndUnknownCodes) {
            EXPECT_EQ(to_string(StatusCode::Ok), "Ok");
            EXPECT_EQ(to_string(StatusCode::Overflow), "Overflow");
            EXPECT_EQ(to_string(StatusCode::InvalidArgument), "InvalidArgument");
            EXPECT_EQ(to_string(StatusCode::OutOfMemory), "OutOfMemory");
            EXPECT_EQ(to_string(StatusCode::OutOfCapacity), "OutOfCapacity");
            EXPECT_EQ(to_string(static_cast<StatusCode>(999)), "Unknown");
        }

        TEST(CoreResult, PropagatesOriginalFailureOnce) {
            int        calls     = 0;
            const auto operation = [&](Status status) -> Result<bool> {
                WG_TRY((++calls, status));
                return false;
            };
            const auto success = operation(StatusCode::Ok);
            EXPECT_TRUE(success);
            EXPECT_FALSE(success.value());
            EXPECT_EQ(calls, 1);
            const auto failure = operation(StatusCode::OutOfCapacity);
            EXPECT_FALSE(failure);
            EXPECT_EQ(failure.status(), StatusCode::OutOfCapacity);
            EXPECT_EQ(calls, 2);
        }

        struct MoveOnly {
            explicit MoveOnly(int& count)
                : live(count) {
                ++live;
            }

            MoveOnly(MoveOnly&& other) noexcept
                : live(other.live) {
                ++live;
            }

            ~MoveOnly() { --live; }

            int& live;
        };

        static_assert(!std::is_copy_constructible_v<Result<MoveOnly>>);

        TEST(CoreResult, OwnsOnlyLivePayloads) {
            int live = 0;
            {
                Result<MoveOnly> first = MoveOnly{live};
                EXPECT_EQ(live, 1);
                auto second = std::move(first);
                EXPECT_EQ(live, 2);
                auto value = std::move(second).value();
                EXPECT_EQ(value.live, 3);
            }
            EXPECT_EQ(live, 0);
            Result<MoveOnly> failure = StatusCode::Overflow;
            const auto       moved   = std::move(failure);
            EXPECT_EQ(moved.status(), StatusCode::Overflow);
        }

        TEST(CoreResult, CopiesValueAndErrorIndependently) {
            const Result<int> original = 7;
            auto              copy     = original;
            copy.value()               = 9;
            EXPECT_EQ(original.value(), 7);
            EXPECT_EQ(copy.value(), 9);
            const Result<int> error       = StatusCode::Overflow;
            const auto        failed_copy = error;
            EXPECT_EQ(failed_copy.status(), error.status());
        }

        TEST(CoreResultDeathTest, RejectsSuccessWithoutPayload) {
            EXPECT_EXIT(static_cast<void>(Result<int>{StatusCode::Ok}), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(CoreResultDeathTest, RejectsFailedAccess) {
            const Result<int> failure = StatusCode::Overflow;
            EXPECT_EXIT(static_cast<void>(failure.value()), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }
    } // namespace
} // namespace wmoge
