// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/containers/hash_map.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/math/affine.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <limits>

namespace wmoge {
    namespace {

        constexpr f32 INF          = std::numeric_limits<f32>::infinity();
        constexpr f32 NOT_A_NUMBER = std::numeric_limits<f32>::quiet_NaN();

        static_assert(Vec3(1, 2, 3) + Vec3(4) == Vec3(5, 6, 7) && Vec3(2, 3, 4) * Vec3(2, 3, 4) == Vec3(4, 9, 16));
        static_assert(
            Vec2i(7, -7) / 2 == Vec2i(3, -3) && 2u * Vec2u(1, 2) == Vec2u(2, 4) && -Vec2(1, -2) == Vec2(-1, 2)
        );
        static_assert(math::cross(Vec3(1, 0, 0), Vec3(0, 1, 0)) == Vec3(0, 0, 1));
        static_assert(math::dot(Vec4(1, 2, 3, 4), Vec4(1)) == 10.0f && Vec4(Vec3(1, 2, 3), 4).xyz() == Vec3(1, 2, 3));
        static_assert(Vec3i(Vec3(1.9f, -1.9f, 0.0f)) == Vec3i(1, -1, 0) && Vec3() == Vec3(0));
        static_assert(!std::is_convertible_v<f32, Vec3> && !std::is_convertible_v<Vec3d, Vec3>);
        static_assert(!std::is_convertible_v<Vec3, Vec3d>);
        static_assert(math::lerp(2.0f, 4.0f, 0.5f) == 3.0f && math::remap(5.0f, 0.0f, 10.0f, 0.0f, 1.0f) == 0.5f);
        static_assert(math::saturate(-1.0f) == 0.0f && math::saturate(2.0f) == 1.0f);
        static_assert(math::smoothstep(0.0f, 2.0f, 1.0f) == 0.5f && math::is_near(INF, INF, 0.0f));
        static_assert(
            math::min(Vec2i(1, 5), Vec2i(3, 2)) == Vec2i(1, 2) && math::max(Vec2i(1, 5), Vec2i(3, 2)) == Vec2i(3, 5)
        );
        static_assert(math::clamp(Vec3(-1, 0.5f, 2), Vec3(0), Vec3(1)) == Vec3(0, 0.5f, 1));
        static_assert(math::reflect(Vec3(1, -1, 0), Vec3(0, 1, 0)) == Vec3(1, 1, 0));

        TEST(MathVec, SelectsComponents) {
            Vec4 v(1, 2, 3, 4);
            v[2] = 5;
            EXPECT_EQ(v, Vec4(1, 2, 5, 4));
            EXPECT_EQ(v[3], 4.0f);
        }

        TEST(MathVec, ClearsNegativeZeroInAbs) {
            const Vec3 v = math::abs(Vec3(-0.0f, -2.0f, -INF));
            EXPECT_FALSE(std::signbit(v.x));
            EXPECT_EQ(v, Vec3(0, 2, INF));
        }

        TEST(MathVec, KeepsNanUnequal) {
            // MSVC folds NaN comparisons incorrectly in constant expressions.
            const volatile f32 source = NOT_A_NUMBER;
            const f32          value  = source;
            EXPECT_FALSE(math::is_near(value, value, 1.0f));
            EXPECT_FALSE(math::is_near(value, 0.0f, 1.0f));
        }

        TEST(MathVec, HandlesDegenerateNormalization) {
            EXPECT_EQ(math::try_normalize(Vec3(0, 3, 4)), Vec3(0, 0.6f, 0.8f));
            for (const Vec3& v : {Vec3(0), Vec3(1e-30f), Vec3(INF, 0, 0), Vec3(NOT_A_NUMBER, 1, 0), Vec3(1e30f)}) {
                EXPECT_FALSE(math::try_normalize(v));
                EXPECT_EQ(math::normalize_or(v, Vec3(1, 0, 0)), Vec3(1, 0, 0));
            }
        }

        TEST(MathVec, HashesIntegerKeys) {
            SystemAllocator     allocator;
            HashMap<Vec3i, int> map(allocator);
            const Hash<Vec2i>   hash;
            map.reserve(4, WG_ALLOC_META("test"));
            map.insert_or_assign(Vec3i(1, -2, 3), 7);
            ASSERT_NE(map.find(Vec3i(1, -2, 3)), nullptr);
            EXPECT_FALSE(map.contains(Vec3i(3, -2, 1)));
            EXPECT_NE(hash(Vec2i(1, 2)), hash(Vec2i(2, 1)));
        }

        TEST(MathMat, MultipliesInDocumentedOrder) {
            const Mat3 a({1, 2, 0}, {0, 1, 0}, {0, 0, 1});
            const Mat3 b({2, 0, 0}, {0, 3, 0}, {0, 0, 4});
            EXPECT_EQ((a * b) * Vec3(1, 1, 1), a * (b * Vec3(1, 1, 1)));
            EXPECT_EQ(a * b, Mat3({2, 6, 0}, {0, 3, 0}, {0, 0, 4}));
            const Affine3 move(Mat3(), {1, 2, 3});
            EXPECT_EQ(move[0].w, 1.0f);
            EXPECT_EQ(math::transform_point(move, Vec3(1)), Vec3(2, 3, 4));
            EXPECT_EQ(math::transform_vector(move, Vec3(1)), Vec3(1));
            const Affine3 scale(b, {});
            EXPECT_EQ(math::transform_point(move * scale, Vec3(1)), Vec3(3, 5, 7));
            EXPECT_EQ(math::to_mat4(move * scale), math::to_mat4(move) * math::to_mat4(scale));
            EXPECT_EQ(math::to_mat4(move) * scale, math::to_mat4(move * scale));
        }

        TEST(MathMat, InvertsAndRejectsSingularInput) {
            const Mat4 m({2, 1, 0, 3}, {0, 1, 4, -1}, {5, 0, 1, 2}, {1, 2, 0, 1});
            EXPECT_TRUE(math::is_near(m * math::inverse(m), Mat4(), 1e-5f));
            EXPECT_TRUE(math::is_near(math::inverse(m) * m, Mat4(), 1e-5f));
            EXPECT_NEAR(math::determinant(m), math::determinant(math::transpose(m)), 1e-4f);
            const Mat3 linear({2, 1, 0}, {0, 1, 4}, {5, 0, 1});
            EXPECT_EQ(math::determinant(linear), 22.0f);
            EXPECT_TRUE(math::is_near(linear * math::inverse(linear), Mat3(), 1e-6f));
            const Affine3 affine(linear, {3, -4, 5});
            EXPECT_TRUE(math::is_near(affine * math::inverse(affine), Affine3(), 1e-5f));

            const Mat3 singular({1, 2, 3}, {2, 4, 6}, {0, 0, 1});
            EXPECT_FALSE(math::try_inverse(singular));
            EXPECT_FALSE(math::try_inverse(Affine3(singular, {})));
            EXPECT_FALSE(math::try_inverse(Mat4({}, {}, {}, {})));
            EXPECT_FALSE(math::try_inverse(Mat3({NOT_A_NUMBER, 0, 0}, {0, 1, 0}, {0, 0, 1})));
        }

        TEST(MathMat, KeepsMirroredNormalsOutward) {
            const Affine3 m(Mat3({-2, 0, 0}, {0, 1, 0}, {0, 0, 3}), {});
            // A plane x + y = c keeps its outward side after the points move.
            const Vec3 normal  = math::normalize(math::normal_matrix(m) * Vec3(1, 1, 0));
            const Vec3 tangent = math::transform_vector(m, Vec3(1, -1, 0));
            const Vec3 outside = math::transform_vector(m, Vec3(1, 1, 0));
            EXPECT_NEAR(math::dot(normal, tangent), 0.0f, 1e-6f);
            EXPECT_GT(math::dot(normal, outside), 0.0f);
        }

        TEST(MathVecDeathTest, RejectsInvalidIndex) {
            EXPECT_EXIT(static_cast<void>(Vec3()[3]), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(static_cast<void>(Affine3()[3]), ::testing::ExitedWithCode(EXIT_FAILURE), "");
        }

#if WG_ENABLE_ASSERTS
        TEST(MathVecDeathTest, AssertsDegenerateInput) {
            EXPECT_EXIT(static_cast<void>(math::normalize(Vec3())), ::testing::ExitedWithCode(EXIT_FAILURE), "");
            EXPECT_EXIT(
                static_cast<void>(math::inverse(Mat3({}, {}, {}))),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
        }
#endif

    } // namespace
} // namespace wmoge
