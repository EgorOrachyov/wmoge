// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/intersection.hpp>
#include <wmoge/math/projection.hpp>
#include <wmoge/math/transform.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace wmoge {
    namespace {

        constexpr f32 TOLERANCE = 1e-5f;

        static_assert(Aabb().is_empty() && !math::contains(Aabb(), Vec3()));
        static_assert(math::merge(Aabb(), Vec3(1, 2, 3)) == Aabb{Vec3(1, 2, 3), Vec3(1, 2, 3)});
        static_assert(math::merge(Aabb(), Aabb{Vec3(0), Vec3(1)}) == Aabb{Vec3(0), Vec3(1)});
        static_assert(math::merge(Aabb(), Aabb()).is_empty());
        static_assert(math::contains(Aabb{Vec3(0), Vec3(2)}, Aabb{Vec3(0), Vec3(1)}));
        static_assert(!math::contains(Aabb{Vec3(0), Vec3(1)}, Aabb{Vec3(0), Vec3(2)}));
        static_assert(math::overlaps(Aabb{Vec3(0), Vec3(1)}, Aabb{Vec3(1), Vec3(2)}));
        static_assert(!math::overlaps(Aabb{Vec3(0), Vec3(1)}, Aabb()) && !math::overlaps(Aabb(), Sphere{Vec3(), 9}));
        static_assert(math::overlaps(Sphere{Vec3(), 1}, Sphere{Vec3(3, 0, 0), 2}));
        static_assert(math::overlaps(Aabb{Vec3(0), Vec3(1)}, Sphere{Vec3(2, 0, 0), 1}));
        static_assert(!math::overlaps(Aabb{Vec3(0), Vec3(1)}, Sphere{Vec3(2, 2, 0), 1}));

        static_assert(math::transform_aabb(Affine3(Mat3(), {1, 2, 3}), Aabb{Vec3(0), Vec3(1)}).max == Vec3(2, 3, 4));
        static_assert(math::orthographic(2.0f, 2.0f, 0.0f, 1.0f)[2] == Vec4(0, 0, 1, 1));
        static_assert(*math::intersect(Ray{{0, 0, 5}, {0, 0, -1}}, Aabb{Vec3(-1), Vec3(1)}) == 4.0f);

        TEST(MathGeometry, MergesSpheres) {
            const Sphere big{Vec3(), 4};
            const Sphere inner{Vec3(1, 0, 0), 1};
            EXPECT_EQ(math::merge(big, inner), big);
            EXPECT_EQ(math::merge(inner, big), big);
            EXPECT_EQ(math::merge(big, big), big);
            const Sphere merged = math::merge(Sphere{Vec3(-2, 0, 0), 1}, Sphere{Vec3(3, 0, 0), 2});
            EXPECT_TRUE(math::is_near(merged.center, Vec3(1, 0, 0), TOLERANCE));
            EXPECT_NEAR(merged.radius, 4.0f, TOLERANCE);
        }

        TEST(MathGeometry, TransformsBounds) {
            const Affine3 m = math::to_affine(
                {.translation = {1, 2, 3}, .rotation = math::from_axis_angle({0, 0, 1}, 0.7f), .scale = {2, -1, 3}}
            );
            const Aabb box{Vec3(-1, -2, -3), Vec3(1, 1, 2)};
            Aabb       expected;
            for (u32 i = 0; i < 8; ++i) {
                const Vec3 corner(
                    i & 1 ? box.max.x : box.min.x,
                    i & 2 ? box.max.y : box.min.y,
                    i & 4 ? box.max.z : box.min.z
                );
                expected = math::merge(expected, math::transform_point(m, corner));
            }
            const Aabb result = math::transform_aabb(m, box);
            EXPECT_TRUE(math::is_near(result.min, expected.min, TOLERANCE));
            EXPECT_TRUE(math::is_near(result.max, expected.max, TOLERANCE));
            EXPECT_EQ(math::transform_aabb(m, Aabb()), Aabb());

            const Sphere sphere = math::transform_sphere(m, {Vec3(1), 2});
            EXPECT_NEAR(sphere.radius, 6.0f, TOLERANCE);
            EXPECT_TRUE(math::is_near(sphere.center, math::transform_point(m, Vec3(1)), TOLERANCE));

            const Affine3 shear(Mat3({1, 1, 0}, {0, 1, 0}, {0, 0, 1}), {});
            const Sphere  grown = math::transform_sphere(shear, {Vec3(), 1});
            for (f32 angle = 0; angle < 6.3f; angle += 0.05f) {
                const Vec3 point = math::transform_point(shear, {std::cos(angle), std::sin(angle), 0});
                EXPECT_LE(math::length(point), grown.radius + TOLERANCE);
            }
        }

        TEST(MathGeometry, ExtractsInwardFrustum) {
            const Transform camera{.translation = {5, 0, 0}, .rotation = math::look_rotation({1, 0, 0}, {0, 1, 0})};
            const Affine3   view   = math::inverse_rigid(math::to_affine(camera));
            const Frustum   finite = math::extract_frustum(math::perspective(1.5f, 1.0f, 1.0f, 10.0f) * view);
            for (const Plane& plane : finite.planes) {
                EXPECT_NEAR(math::length(plane.normal), 1.0f, TOLERANCE);
                EXPECT_GT(math::signed_distance(plane, {10, 0, 0}), 0.0f);
            }
            EXPECT_NEAR(math::signed_distance(finite.planes[4], {6, 0, 0}), 0.0f, TOLERANCE);
            EXPECT_NEAR(math::signed_distance(finite.planes[5], {15, 0, 0}), 0.0f, 1e-4f);
            // The camera looks along +X, so its left side faces -Z.
            EXPECT_LT(math::signed_distance(finite.planes[0], {10, 0, -20}), 0.0f);
            EXPECT_LT(math::signed_distance(finite.planes[3], {10, 20, 0}), 0.0f);

            EXPECT_TRUE(math::overlaps(finite, Aabb{Vec3(9, -1, -1), Vec3(11, 1, 1)}));
            EXPECT_FALSE(math::overlaps(finite, Aabb{Vec3(0), Vec3(1)}));
            EXPECT_FALSE(math::overlaps(finite, Aabb()));
            EXPECT_TRUE(math::overlaps(finite, Sphere{Vec3(16, 0, 0), 2}));
            EXPECT_FALSE(math::overlaps(finite, Sphere{Vec3(20, 0, 0), 2}));
        }

        TEST(MathGeometry, KeepsInfiniteFrustumFinite) {
            const Transform camera{.translation = {5, 7, 9}, .rotation = math::look_rotation({1, 2, 3}, {0, 1, 0})};
            const Affine3   view    = math::inverse_rigid(math::to_affine(camera));
            const Frustum   frustum = math::extract_frustum(math::perspective_infinite(1.0f, 1.5f, 0.1f) * view);
            for (const Plane& plane : frustum.planes) {
                EXPECT_TRUE(std::isfinite(plane.distance) && std::isfinite(math::dot(plane.normal, Vec3(1))));
            }
            EXPECT_EQ(frustum.planes[5].normal, Vec3());
            EXPECT_GT(frustum.planes[5].distance, 0.0f);
            const Vec3 distant = camera.translation + math::normalize(Vec3(1, 2, 3)) * 1e6f;
            EXPECT_TRUE(math::overlaps(frustum, Sphere{distant, 1}));
            EXPECT_TRUE(math::overlaps(frustum, Aabb{distant, distant + Vec3(1)}));
        }

        TEST(MathIntersection, FindsPlanes) {
            const Plane floor{{0, 1, 0}, -1};
            EXPECT_EQ(math::intersect(Ray{{0, 3, 0}, {0, -1, 0}}, floor), 2.0f);
            EXPECT_EQ(math::intersect(Ray{{0, 0, 0}, {0, 1, 0}}, floor), 1.0f);
            EXPECT_EQ(math::intersect(Ray{{0, 1, 0}, {1, 0, 0}}, floor), 0.0f);
            EXPECT_FALSE(math::intersect(Ray{{0, 3, 0}, {0, 1, 0}}, floor));
            EXPECT_FALSE(math::intersect(Ray{{0, 3, 0}, {1, 0, 0}}, floor));
        }

        TEST(MathIntersection, FindsBoxes) {
            const Aabb box{Vec3(-1), Vec3(1)};
            EXPECT_EQ(math::intersect(Ray{{0, 0, 5}, {0, 0, -1}}, box), 4.0f);
            EXPECT_EQ(math::intersect(Ray{{0, 0, 0}, {0, 0, -1}}, box), 0.0f);
            EXPECT_EQ(math::intersect(Ray{{1, 1, 5}, {0, 0, -1}}, box), 4.0f);
            EXPECT_FALSE(math::intersect(Ray{{0, 0, 5}, {0, 0, 1}}, box));
            EXPECT_FALSE(math::intersect(Ray{{2, 0, 5}, {0, 0, -1}}, box));
            EXPECT_FALSE(math::intersect(Ray{}, Aabb()));
            EXPECT_EQ(math::intersect(Ray{{0, 0, 5}, {0, 0, -1}}, Aabb{Vec3(-1, -1, 0), Vec3(1, 1, 0)}), 5.0f);
        }

        TEST(MathIntersection, FindsSpheres) {
            const Sphere sphere{{0, 0, -10}, 2};
            EXPECT_EQ(math::intersect(Ray{}, sphere), 8.0f);
            EXPECT_EQ(math::intersect(Ray{{0, 0, -9}, {1, 0, 0}}, sphere), 0.0f);
            EXPECT_EQ(math::intersect(Ray{{2, 0, 0}, {0, 0, -1}}, sphere), 10.0f);
            EXPECT_FALSE(math::intersect(Ray{{2.1f, 0, 0}, {0, 0, -1}}, sphere));
            EXPECT_FALSE(math::intersect(Ray{{0, 0, 0}, {0, 0, 1}}, sphere));
            EXPECT_NEAR(*math::intersect(Ray{}, Sphere{{0, 0, -1e5f}, 1}), 99999.0f, 0.01f);
        }

        TEST(MathIntersection, FindsBothTriangleSides) {
            const Vec3 a(0, 0, 0);
            const Vec3 b(2, 0, 0);
            const Vec3 c(0, 2, 0);
            EXPECT_EQ(math::intersect_triangle({{0.5f, 0.5f, 3}, {0, 0, -1}}, a, b, c), 3.0f);
            EXPECT_EQ(math::intersect_triangle({{0.5f, 0.5f, -3}, {0, 0, 1}}, a, b, c), 3.0f);
            EXPECT_EQ(math::intersect_triangle({{1, 1, 3}, {0, 0, -1}}, a, b, c), 3.0f);
            EXPECT_FALSE(math::intersect_triangle({{1.5f, 1.5f, 3}, {0, 0, -1}}, a, b, c));
            EXPECT_FALSE(math::intersect_triangle({{0.5f, 0.5f, 3}, {0, 0, 1}}, a, b, c));
            EXPECT_FALSE(math::intersect_triangle({{-1, 0.5f, 0}, {1, 0, 0}}, a, b, c));
            EXPECT_FALSE(math::intersect_triangle({{0.5f, 0, 3}, {0, 0, -1}}, a, b, b));
        }

    } // namespace
} // namespace wmoge
