// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/projection.hpp>
#include <wmoge/math/transform.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <numbers>

namespace wmoge {
    namespace {

        constexpr f32 PI        = std::numbers::pi_v<f32>;
        constexpr f32 TOLERANCE = 1e-5f;

        Vec3 project(const Mat4& m, const Vec3& v) {
            const Vec4 clip = m * Vec4(v, 1.0f);
            return clip.xyz() / clip.w;
        }

        TEST(MathQuat, RotatesCounterclockwise) {
            const Quat x = math::from_axis_angle({1, 0, 0}, PI / 2);
            const Quat y = math::from_axis_angle({0, 1, 0}, PI / 2);
            const Quat z = math::from_axis_angle({0, 0, 1}, PI / 2);
            EXPECT_TRUE(math::is_near(math::rotate(x, {0, 1, 0}), Vec3(0, 0, 1), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::rotate(y, {0, 0, 1}), Vec3(1, 0, 0), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::rotate(z, {1, 0, 0}), Vec3(0, 1, 0), TOLERANCE));

            const Vec3 v(1, 2, 3);
            EXPECT_TRUE(math::is_near(math::rotate(x * y, v), math::rotate(x, math::rotate(y, v)), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::to_mat3(x * y), math::to_mat3(x) * math::to_mat3(y), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::to_mat3(x * y) * v, math::rotate(x * y, v), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::conjugate(x) * x, Quat(), TOLERANCE));
        }

        TEST(MathQuat, ComposesEulerAsYawPitchRoll) {
            const EulerAngles angles{.pitch = 0.4f, .yaw = -2.5f, .roll = 1.2f};
            const Quat        expected = math::from_axis_angle({0, 1, 0}, angles.yaw)
                                         * math::from_axis_angle({1, 0, 0}, angles.pitch)
                                         * math::from_axis_angle({0, 0, 1}, angles.roll);
            const Quat        q        = math::from_euler(angles);
            const EulerAngles decoded  = math::to_euler(q);
            EXPECT_TRUE(math::is_near(q, expected, TOLERANCE));
            EXPECT_NEAR(decoded.pitch, angles.pitch, TOLERANCE);
            EXPECT_NEAR(decoded.yaw, angles.yaw, TOLERANCE);
            EXPECT_NEAR(decoded.roll, angles.roll, TOLERANCE);
        }

        TEST(MathQuat, RoundTripsRotationsNearGimbalLock) {
            for (const f32 pitch : {-PI / 2, -PI / 2 + 1e-3f, -PI / 2 + 1e-4f, 0.0f, PI / 2 - 1e-4f, PI / 2}) {
                for (const f32 yaw : {-3.0f, 0.5f, 2.0f}) {
                    const Quat q = math::from_euler({.pitch = pitch, .yaw = yaw, .roll = 0.7f});
                    EXPECT_TRUE(math::is_same_rotation(math::from_euler(math::to_euler(q)), q, 1e-3f)) << pitch << yaw;
                    EXPECT_TRUE(math::is_same_rotation(math::to_quat(math::to_mat3(q)), q, TOLERANCE));
                }
            }
        }

        TEST(MathQuat, ConvertsEveryMatrixBranch) {
            for (const Vec3& axis : {Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1), math::normalize(Vec3(1, -2, 3))}) {
                for (const f32 angle : {0.0f, 1.0f, 3.0f, PI}) {
                    const Quat q = math::from_axis_angle(axis, angle);
                    EXPECT_TRUE(math::is_same_rotation(math::to_quat(math::to_mat3(q)), q, TOLERANCE));
                }
            }
        }

        TEST(MathQuat, LooksAlongNegativeZ) {
            const Quat identity = math::look_rotation({0, 0, -5}, {0, 1, 0});
            EXPECT_TRUE(math::is_same_rotation(identity, Quat(), TOLERANCE));
            const Vec3 forward = math::normalize(Vec3(1, 2, 3));
            const Quat q       = math::look_rotation(forward, {0, 1, 0});
            EXPECT_TRUE(math::is_near(math::rotate(q, {0, 0, -1}), forward, TOLERANCE));
            EXPECT_NEAR(math::rotate(q, {1, 0, 0}).y, 0.0f, TOLERANCE);
            EXPECT_GT(math::rotate(q, {0, 1, 0}).y, 0.0f);
        }

        TEST(MathQuat, InterpolatesAlongShortestPath) {
            const Quat a = math::from_axis_angle({0, 1, 0}, 0.2f);
            const Quat b = math::from_axis_angle({0, 1, 0}, 1.4f);
            const Quat c(-b.x, -b.y, -b.z, -b.w);
            const Quat middle  = math::from_axis_angle({0, 1, 0}, 0.8f);
            const Quat quarter = math::from_axis_angle({0, 1, 0}, 0.5f);
            for (const Quat& target : {b, c}) {
                EXPECT_TRUE(math::is_near(math::slerp(a, target, 0.5f), middle, TOLERANCE));
                EXPECT_TRUE(math::is_near(math::nlerp(a, target, 0.5f), middle, TOLERANCE));
                EXPECT_TRUE(math::is_near(math::slerp(a, target, 0.25f), quarter, TOLERANCE));
                EXPECT_TRUE(math::is_same_rotation(math::slerp(a, target, 1.0f), b, TOLERANCE));
            }
            EXPECT_TRUE(math::is_near(math::slerp(a, a, 0.3f), a, TOLERANCE));
        }

        TEST(MathTransform, AppliesScaleRotationTranslation) {
            const Transform t{
                .translation = {10, 0, 0},
                .rotation    = math::from_axis_angle({0, 0, 1}, PI / 2),
                .scale       = {2, 1, 1},
            };
            const Affine3 m = math::to_affine(t);
            EXPECT_TRUE(math::is_near(math::transform_point(m, {1, 0, 0}), Vec3(10, 2, 0), TOLERANCE));

            const Transform child{.rotation = math::from_axis_angle({0, 0, 1}, 0.5f), .scale = {1, 3, 1}};
            const Affine3   world = m * math::to_affine(child);
            EXPECT_TRUE(
                math::is_near(math::to_mat4(world), math::to_mat4(m) * math::to_mat4(math::to_affine(child)), TOLERANCE)
            );
            EXPECT_FALSE(math::try_decompose(world, 0.01f));
        }

        TEST(MathTransform, DecomposesWithMirroring) {
            const Transform source{
                .translation = {1, 2, 3},
                .rotation    = math::normalize(Quat(0.1f, 0.7f, -0.3f, 0.4f)),
                .scale       = {-2, 0.5f, 3},
            };
            const auto result = math::try_decompose(math::to_affine(source), 1e-4f);
            ASSERT_TRUE(result);
            EXPECT_TRUE(math::is_near(result->scale, source.scale, TOLERANCE));
            EXPECT_TRUE(math::is_same_rotation(result->rotation, source.rotation, TOLERANCE));
            EXPECT_EQ(result->translation, source.translation);

            const auto mirrored = math::try_decompose(math::to_affine({.scale = {1, -1, 1}}), 1e-4f);
            ASSERT_TRUE(mirrored);
            EXPECT_LT(mirrored->scale.x, 0.0f);
            EXPECT_TRUE(math::is_near(math::to_affine(*mirrored), math::to_affine({.scale = {1, -1, 1}}), TOLERANCE));
            EXPECT_FALSE(math::try_decompose(math::to_affine({.scale = {1, 0, 1}}), 1.0f));
            EXPECT_FALSE(
                math::try_decompose(Affine3(Mat3({std::numeric_limits<f32>::quiet_NaN(), 0, 0}, {}, {}), {}), 1.0f)
            );
        }

        TEST(MathTransform, CombinesLikeMatrices) {
            const Transform parent{
                .translation = {1, 2, 3},
                .rotation    = math::normalize(Quat(0.1f, 0.7f, -0.3f, 0.4f)),
                .scale       = {2, 2, 2},
            };
            const Transform uneven{.translation = {1, 2, 3}, .rotation = parent.rotation, .scale = {2, 1, 3}};
            const Transform moved{.translation = {4, 5, 6}, .scale = {1, -2, 3}};
            const Transform turned{
                .translation = {4, 5, 6},
                .rotation    = math::from_axis_angle({0, 1, 0}, math::to_radians(90.0f)),
                .scale       = {1, 2, 3},
            };
            const auto expect_match = [](const Transform& a, const Transform& b) {
                const Affine3 expected = math::to_affine(a) * math::to_affine(b);
                EXPECT_TRUE(math::is_near(math::to_affine(math::combine(a, b)), expected, 1e-4f));
            };
            expect_match(parent, moved);
            expect_match(parent, turned);
            expect_match(uneven, moved);
            expect_match(uneven, turned);

            // Shear is lost, but the position stays right.
            const Transform sheared = math::combine(uneven, {.translation = {1, 1, 1}, .rotation = parent.rotation});
            EXPECT_TRUE(
                math::is_near(sheared.translation, math::transform_point(math::to_affine(uneven), {1, 1, 1}), 1e-4f)
            );
        }

        TEST(MathTransform, InterpolatesEndpoints) {
            const Transform a{.translation = {1, 0, 0}, .scale = {1, 1, 1}};
            const Transform b{
                .translation = {3, 0, 0},
                .rotation    = math::from_axis_angle({0, 1, 0}, 1.0f),
                .scale       = {3, 3, 3}
            };
            const Transform half = math::interpolate(a, b, 0.5f);
            EXPECT_EQ(half.translation, Vec3(2, 0, 0));
            EXPECT_EQ(half.scale, Vec3(2));
            EXPECT_TRUE(math::is_near(half.rotation, math::from_axis_angle({0, 1, 0}, 0.5f), TOLERANCE));
        }

        TEST(MathProjection, MapsReversedDepthAndUpwardClip) {
            const Mat4 infinite = math::perspective_infinite(PI / 2, 2.0f, 0.5f);
            const Mat4 finite   = math::perspective(PI / 2, 2.0f, 0.5f, 100.0f);
            const Mat4 parallel = math::orthographic(20.0f, 10.0f, 0.0f, 100.0f);
            EXPECT_NEAR(project(infinite, {0, 0, -0.5f}).z, 1.0f, TOLERANCE);
            EXPECT_NEAR(project(infinite, {0, 0, -1e9f}).z, 0.0f, TOLERANCE);
            EXPECT_EQ((infinite * Vec4(0, 0, -1, 0)).z, 0.0f);
            EXPECT_NEAR(project(finite, {0, 0, -0.5f}).z, 1.0f, TOLERANCE);
            EXPECT_NEAR(project(finite, {0, 0, -100}).z, 0.0f, TOLERANCE);
            EXPECT_TRUE(math::is_near(project(finite, {2, 1, -1}), {1, 1, project(finite, {0, 0, -1}).z}, TOLERANCE));
            EXPECT_TRUE(math::is_near(project(parallel, {10, 5, 0}), Vec3(1), TOLERANCE));
            EXPECT_TRUE(math::is_near(project(parallel, {-10, -5, -100}), Vec3(-1, -1, 0), TOLERANCE));
        }

        TEST(MathProjection, DerivesViewFromCamera) {
            const Transform camera{.translation = {5, 1, 2}, .rotation = math::look_rotation({1, 0, 0}, {0, 1, 0})};
            const Affine3   view_from_world = math::inverse_rigid(math::to_affine(camera));
            EXPECT_TRUE(math::is_near(math::transform_point(view_from_world, {8, 1, 2}), Vec3(0, 0, -3), TOLERANCE));
            EXPECT_TRUE(math::is_near(math::transform_point(view_from_world, {8, 2, 2}), Vec3(0, 1, -3), TOLERANCE));
            EXPECT_TRUE(math::is_near(view_from_world, math::inverse(math::to_affine(camera)), TOLERANCE));
        }

    } // namespace
} // namespace wmoge
