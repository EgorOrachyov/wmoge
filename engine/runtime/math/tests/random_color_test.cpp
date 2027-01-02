// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/color.hpp>
#include <wmoge/math/random.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <limits>

namespace wmoge {
    namespace {

        TEST(MathRandom, MatchesReferenceSequence) {
            // Output of pcg32-demo from the PCG basic C implementation.
            Random random(42, 54);
            for (const u32 expected :
                 {0xA15C'02B7u, 0x7B47'F409u, 0xBA1D'3330u, 0x83D2'F293u, 0xBFA4'784Bu, 0xCBED'606Eu}) {
                EXPECT_EQ(random.next_u32(), expected);
            }
        }

        TEST(MathRandom, MixesIndices) {
            struct Case {
                u64 seed;
                u64 index;
                u32 expected[3];
            };
            constexpr u64 MAX_VALUE = ~u64{0};
            const Case    cases[]   = {
                {42, 0, {0x0A5E'531Au, 0xB418'20DBu, 0x966E'0CA3u}},
                {42, 1, {0x9B9C'F715u, 0x5C30'C3ACu, 0xF989'47DAu}},
                {MAX_VALUE, MAX_VALUE, {0x1F80'3ED7u, 0xB18C'81D4u, 0x4FA5'3F0Eu}},
            };
            for (const Case& item : cases) {
                Random random = Random::from_index(item.seed, item.index);
                for (const u32 expected : item.expected) {
                    EXPECT_EQ(random.next_u32(), expected);
                }
            }
        }

        TEST(MathRandom, RespectsBounds) {
            Random random(1, 2);
            u32    counts[3]{};
            for (int i = 0; i < 3000; ++i) {
                ++counts[random.next_u32(3)];
                EXPECT_EQ(random.next_u32(1), 0u);
                const f32 unit = random.next_f32();
                EXPECT_TRUE(unit >= 0.0f && unit < 1.0f);
                const f32 scaled = random.next_f32(-2.0f, 3.0f);
                EXPECT_TRUE(scaled >= -2.0f && scaled <= 3.0f);
            }
            for (const u32 count : counts) {
                EXPECT_NEAR(count, 1000.0, 150.0);
            }
        }

        TEST(MathRandom, NeverExceedsRoundedRange) {
            // Rounding max - min up would otherwise allow results above max.
            constexpr f32 MAX_VALUE = 1e-7f;
            for (u64 i = 0; i < 100'000; ++i) {
                Random random = Random::from_index(3, i);
                ASSERT_LE(random.next_f32(-1.0f, MAX_VALUE), MAX_VALUE);
            }
        }

        TEST(MathRandomDeathTest, RejectsZeroBound) {
            Random random(1, 2);
            EXPECT_EXIT(random.next_u32(0), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

        TEST(MathColor, RoundTripsEveryCode) {
            for (u32 i = 0; i < 256; ++i) {
                const auto       value = static_cast<u8>(i);
                const ColorSrgb8 color{value, value, value, value};
                EXPECT_EQ(math::to_srgb8(math::to_linear(color)), color);
            }
        }

        TEST(MathColor, EncodesAndClamps) {
            constexpr f32 NOT_A_NUMBER = std::numeric_limits<f32>::quiet_NaN();
            EXPECT_EQ(math::to_srgb8({0.5f, 2.0f, -1.0f, 0.5f}), (ColorSrgb8{188, 255, 0, 128}));
            EXPECT_EQ(math::to_srgb8({NOT_A_NUMBER, 0, 0, NOT_A_NUMBER}), (ColorSrgb8{0, 0, 0, 0}));
            EXPECT_NEAR(math::to_linear({128, 0, 0, 128}).r, 0.215861f, 1e-5f);
            EXPECT_NEAR(math::to_linear({128, 0, 0, 128}).a, 0.501961f, 1e-5f);
        }

    } // namespace
} // namespace wmoge
