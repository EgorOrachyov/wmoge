// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_ui/tweakable.hpp>

#include <gtest/gtest.h>

#include <type_traits>

namespace wmoge::debug_ui {

    namespace {

        enum class Mode : u8 {
            Off,
            Simple,
            Full,
            Count,
        };

        [[nodiscard, maybe_unused]] constexpr StringView to_string(Mode mode) noexcept {
            constexpr StringView NAMES[] = {"Off", "Simple", "Full"};
            return NAMES[static_cast<u32>(mode)];
        }

        WG_TWEAKABLE(bool, IS_ENABLED, true);
        WG_TWEAKABLE(i32, OFFSET, -3, -10, 10);
        WG_TWEAKABLE(u32, LIMIT, 4, 1, 16);
        WG_TWEAKABLE(f32, AMOUNT, 0.15f, 0.0f, 1.0f);
        WG_TWEAKABLE(Mode, MODE, Mode::Simple);
        WG_TWEAKABLE(Vec2, SIZE, Vec2(1.0f, 2.0f), 0.0f, 4.0f);
        WG_TWEAKABLE(Vec3, DIRECTION, Vec3(0.0f, 1.0f, 0.0f), -1.0f, 1.0f);
        WG_TWEAKABLE(Vec4, WEIGHTS, Vec4(1.0f, 2.0f, 3.0f, 4.0f), 0.0f, 4.0f);
        WG_TWEAKABLE(Color, TINT, Color(1.0f, 0.5f, 0.25f, 1.0f));

        TEST(Tweakable, ReadsLikeConstants) {
            u32 count = 0;
            if (IS_ENABLED) {
                ++count;
            }

            EXPECT_EQ(count, 1u);
            EXPECT_EQ(OFFSET + 1, -2);
            EXPECT_EQ(LIMIT * 2u, 8u);
            EXPECT_EQ(AMOUNT * 2.0f, 0.3f);
            EXPECT_TRUE(AMOUNT < 0.2f);
            EXPECT_TRUE(MODE == Mode::Simple);
            EXPECT_EQ(Vec2(SIZE).y, 2.0f);
            EXPECT_EQ(Vec3(DIRECTION).y, 1.0f);
            EXPECT_EQ(Vec4(WEIGHTS).w, 4.0f);
            EXPECT_EQ(Color(TINT).b, 0.25f);
            switch (MODE) {
                case Mode::Simple:
                    break;
                default:
                    FAIL();
            }
        }

#if WG_ENABLE_NON_RETAIL
        TEST(Tweakable, CannotBeCopied) {
            using Number = Tweakable<f32>;
            EXPECT_FALSE(std::is_copy_constructible_v<Number>);
            EXPECT_FALSE(std::is_copy_assignable_v<Number>);
            EXPECT_TRUE(std::is_trivially_destructible_v<Number>);
            EXPECT_EQ(AMOUNT.get_name(), "AMOUNT");
            EXPECT_FALSE(AMOUNT.is_changed());
        }

    #if WG_ENABLE_ASSERTS
        TEST(TweakableDeathTest, BackgroundTasksCannotReadIt) {
            const ExecutionScope scope({.allow_frame_data = false});
            EXPECT_DEATH(static_cast<void>(AMOUNT * 2.0f), "");
        }
    #endif
#else
        static_assert(IS_ENABLED && LIMIT == 4 && AMOUNT == 0.15f && MODE == Mode::Simple);
        static_assert(std::is_same_v<decltype(AMOUNT), const f32>);
#endif

    } // namespace

} // namespace wmoge::debug_ui
