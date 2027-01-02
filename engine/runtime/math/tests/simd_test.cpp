// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/batch.hpp>
#include <wmoge/math/random.hpp>
#include <wmoge/math/simd.hpp>
#include <wmoge/math/simd_scalar.inl>
#include <wmoge/math/transform.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace wmoge {
    namespace {

#if WG_ENABLE_SIMD && WG_HAS_SSE2
        namespace native = simd::sse2;
#elif WG_ENABLE_SIMD && WG_HAS_NEON
        namespace native = simd::neon;
#else
        namespace native = simd::scalar;
#endif
        namespace reference = simd::scalar;

        template<typename Register, typename T>
        void expect_lanes(const Register& value, T x, T y, T z, T w) {
            alignas(16) T lanes[4];
            value.store_aligned(lanes);
            const T expected[] = {x, y, z, w};
            for (usize i = 0; i < 4; ++i) {
                EXPECT_EQ(lanes[i], expected[i]) << i;
            }
        }

        template<typename F>
        void check_float() {
            const F a = F::set(1, -2, 3, -4);
            const F b = F::set(4, 2, 3, -8);
            expect_lanes(a + b, 5.0f, 0.0f, 6.0f, -12.0f);
            expect_lanes(a - b, -3.0f, -4.0f, 0.0f, 4.0f);
            expect_lanes(a * b, 4.0f, -4.0f, 9.0f, 32.0f);
            expect_lanes(a / b, 0.25f, -1.0f, 1.0f, 0.5f);
            expect_lanes(-a, -1.0f, 2.0f, -3.0f, 4.0f);
            expect_lanes(min(a, b), 1.0f, -2.0f, 3.0f, -8.0f);
            expect_lanes(max(a, b), 4.0f, 2.0f, 3.0f, -4.0f);
            expect_lanes(abs(a), 1.0f, 2.0f, 3.0f, 4.0f);
            expect_lanes(sqrt(F::set(0, 1, 4, 9)), 0.0f, 1.0f, 2.0f, 3.0f);
            expect_lanes(mul_add(a, b, F::splat(1)), 5.0f, -3.0f, 10.0f, 33.0f);
            EXPECT_EQ(less(a, b).bits(), 0b0011u);
            EXPECT_EQ(less_equal(a, b).bits(), 0b0111u);
            EXPECT_EQ(equal(a, b).bits(), 0b0100u);
            EXPECT_EQ((~less(a, b)).bits(), 0b1100u);
            EXPECT_EQ((less(a, b) & less_equal(b, a)).bits(), 0u);
            EXPECT_TRUE((less(a, b) | less_equal(b, a)).all());
            EXPECT_TRUE(equal(a, b).any() && !equal(a, b).all() && !less(a, a).any());
            expect_lanes(select(less(a, b), a, b), 1.0f, -2.0f, 3.0f, -8.0f);
            EXPECT_EQ(reduce_add(a), -2.0f);
            EXPECT_EQ(reduce_min(a), -4.0f);
            EXPECT_EQ(reduce_max(a), 3.0f);
            const f32 NOT_A_NUMBER = std::nanf("");
            EXPECT_FALSE(less(F::splat(NOT_A_NUMBER), a).any() || equal(F::splat(NOT_A_NUMBER), a).any());

            f32 memory[6] = {0, 1, 2, 3, 4, 5};
            expect_lanes(F::load_unaligned(memory + 1), 1.0f, 2.0f, 3.0f, 4.0f);
            a.store3(memory + 1);
            EXPECT_EQ(memory[0], 0.0f);
            EXPECT_EQ(memory[3], 3.0f);
            EXPECT_EQ(memory[4], 4.0f);
            b.store_unaligned(memory + 1);
            EXPECT_EQ(memory[4], -8.0f);
        }

        template<typename I, typename T>
        void check_integer() {
            const auto wrap = [](u32 value) { return static_cast<T>(value); };
            const I    a    = I::set(wrap(1), wrap(~0u), wrap(0x8000'0000u), wrap(70'000));
            const I    b    = I::set(wrap(3), wrap(2), wrap(1), wrap(70'000));
            expect_lanes(a + b, wrap(4), wrap(1), wrap(0x8000'0001u), wrap(140'000));
            expect_lanes(a - b, wrap(~1u), wrap(~2u), wrap(0x7FFF'FFFFu), wrap(0));
            expect_lanes(a * b, wrap(3), wrap(~1u), wrap(0x8000'0000u), wrap(70'000u * 70'000u));
            expect_lanes(a & b, wrap(1), wrap(2), wrap(0), wrap(70'000));
            expect_lanes(a | b, wrap(3), wrap(~0u), wrap(0x8000'0001u), wrap(70'000));
            expect_lanes(a ^ b, wrap(2), wrap(~2u), wrap(0x8000'0001u), wrap(0));
            expect_lanes(~b, wrap(~3u), wrap(~2u), wrap(~1u), wrap(~70'000u));
            expect_lanes(shift_left<4>(a), wrap(16), wrap(~15u), wrap(0), wrap(1'120'000));
            expect_lanes(shift_right<4>(a), wrap(0), wrap(~0u) >> 4, wrap(0x8000'0000u) >> 4, wrap(4375));
            EXPECT_EQ(equal(a, b).bits(), 0b1000u);
            EXPECT_EQ(less(a, b).bits(), std::is_signed_v<T> ? 0b0111u : 0b0001u);
            expect_lanes(select(equal(a, b), a, b), wrap(3), wrap(2), wrap(1), wrap(70'000));
            EXPECT_EQ(reduce_add(a), wrap(1u + ~0u + 0x8000'0000u + 70'000u));
            alignas(16) const T memory[5] = {1, 2, 3, 4, 5};
            expect_lanes(I::load_aligned(memory), T(1), T(2), T(3), T(4));
            expect_lanes(I::load_unaligned(memory + 1), T(2), T(3), T(4), T(5));
            expect_lanes(I::splat(9), T(9), T(9), T(9), T(9));
        }

        TEST(MathSimd, MatchesExpectedLanesInBothBackends) {
            check_float<native::F32x4>();
            check_float<reference::F32x4>();
            check_integer<native::I32x4, i32>();
            check_integer<reference::I32x4, i32>();
            check_integer<native::U32x4, u32>();
            check_integer<reference::U32x4, u32>();
        }

        Affine3 make_affine(Random& random) {
            const auto next = [&random] { return random.next_f32(-2.0f, 2.0f); };
            const auto row  = [&next] {
                const f32 x = next();
                const f32 y = next();
                const f32 z = next();
                return Vec4(x, y, z, next());
            };
            const Vec4 x = row();
            const Vec4 y = row();
            return {x, y, row()};
        }

        TEST(MathBatch, MatchesValueOperations) {
            constexpr usize COUNT     = 17;
            constexpr f32   TOLERANCE = 1e-5f;

            Random  random(7, 1);
            Vec3    points[COUNT];
            Aabb    boxes[COUNT];
            Affine3 left[COUNT];
            Affine3 right[COUNT];
            for (usize i = 0; i < COUNT; ++i) {
                left[i]   = make_affine(random);
                right[i]  = make_affine(random);
                points[i] = right[i].get_translation();
                if (i % 4 != 0) {
                    boxes[i] = math::merge(math::merge(Aabb(), points[i]), left[i].get_translation());
                }
            }

            const Affine3 m = make_affine(random);
            Vec3          moved[COUNT + 1];
            Aabb          moved_boxes[COUNT + 1];
            Affine3       products[COUNT];
            moved[COUNT]       = Vec3(99);
            moved_boxes[COUNT] = {Vec3(98), Vec3(99)};
            math::transform_points(m, points, Span<Vec3>(moved, COUNT));
            math::transform_aabbs(m, boxes, Span<Aabb>(moved_boxes, COUNT));
            math::multiply(left, right, products);
            for (usize i = 0; i < COUNT; ++i) {
                const Aabb expected = math::transform_aabb(m, boxes[i]);
                EXPECT_TRUE(math::is_near(moved[i], math::transform_point(m, points[i]), TOLERANCE));
                EXPECT_TRUE(math::is_near(moved_boxes[i].min, expected.min, TOLERANCE));
                EXPECT_TRUE(math::is_near(moved_boxes[i].max, expected.max, TOLERANCE));
                EXPECT_TRUE(math::is_near(products[i], left[i] * right[i], TOLERANCE));
            }
            EXPECT_EQ(moved_boxes[0], Aabb());
            EXPECT_EQ(moved[COUNT], Vec3(99));
            EXPECT_EQ(moved_boxes[COUNT], (Aabb{Vec3(98), Vec3(99)}));

            Affine3 in_place[COUNT];
            std::copy(std::begin(left), std::end(left), in_place);
            math::multiply(in_place, right, in_place);
            math::multiply(left, right, right);
            math::transform_points(m, points, points);
            math::transform_aabbs(m, boxes, boxes);
            for (usize i = 0; i < COUNT; ++i) {
                EXPECT_EQ(in_place[i], products[i]);
                EXPECT_EQ(right[i], products[i]);
                EXPECT_EQ(points[i], moved[i]);
                EXPECT_EQ(boxes[i], moved_boxes[i]);
            }
            math::transform_points(m, {}, {});
        }

        TEST(MathBatchDeathTest, RejectsMismatchedLengths) {
            Vec3    points[2];
            Aabb    boxes[2];
            Affine3 affines[2];
            EXPECT_EXIT(
                math::transform_points({}, points, Span<Vec3>(points, 1)),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            EXPECT_EXIT(
                math::transform_aabbs({}, boxes, Span<Aabb>(boxes, 1)),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
            EXPECT_EXIT(
                math::multiply(affines, Span<Affine3>(affines, 1), affines),
                ::testing::ExitedWithCode(EXIT_FAILURE),
                ""
            );
        }

    } // namespace
} // namespace wmoge
