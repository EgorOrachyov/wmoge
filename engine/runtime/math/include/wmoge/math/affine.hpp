// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/mat.hpp>

namespace wmoge {

    /** @brief Affine transform in three rows. Translation is the last column and the last row is implicit. */
    struct Affine3 {
        constexpr Affine3() noexcept = default;
        constexpr Affine3(const Vec4& row0, const Vec4& row1, const Vec4& row2) noexcept
            : rows{row0, row1, row2} {}

        constexpr Affine3(const Mat3& linear, const Vec3& translation) noexcept
            : rows{
                  {linear.rows[0], translation.x},
                  {linear.rows[1], translation.y},
                  {linear.rows[2], translation.z},
              } {}

        constexpr bool operator==(const Affine3&) const noexcept = default;

        [[nodiscard]] constexpr Vec4& operator[](usize index) noexcept {
            WG_VERIFY(index < 3);
            return rows[index];
        }

        [[nodiscard]] constexpr const Vec4& operator[](usize index) const noexcept {
            WG_VERIFY(index < 3);
            return rows[index];
        }

        [[nodiscard]] constexpr Mat3 get_linear() const noexcept {
            return {rows[0].xyz(), rows[1].xyz(), rows[2].xyz()};
        }

        [[nodiscard]] constexpr Vec3 get_translation() const noexcept { return {rows[0].w, rows[1].w, rows[2].w}; }

        Vec4 rows[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
    };

    static_assert(sizeof(Affine3) == 48 && alignof(Affine3) == 4);
    static_assert(std::is_trivially_copyable_v<Affine3> && std::is_standard_layout_v<Affine3>);

    /** @brief Compose transforms. The right operand applies first. */
    [[nodiscard]] constexpr Affine3 operator*(const Affine3& lhs, const Affine3& rhs) noexcept {
        Affine3 result;
        for (usize i = 0; i < 3; ++i) {
            const Vec4& row = lhs.rows[i];
            result.rows[i]  = rhs.rows[0] * row.x + rhs.rows[1] * row.y + rhs.rows[2] * row.z;
            result.rows[i].w += row.w;
        }
        return result;
    }

    /** @brief Extend a projection, as in clip_from_view * view_from_world. */
    [[nodiscard]] constexpr Mat4 operator*(const Mat4& lhs, const Affine3& rhs) noexcept {
        Mat4 result;
        for (usize i = 0; i < 4; ++i) {
            const Vec4& row = lhs.rows[i];
            result.rows[i]  = rhs.rows[0] * row.x + rhs.rows[1] * row.y + rhs.rows[2] * row.z;
            result.rows[i].w += row.w;
        }
        return result;
    }

} // namespace wmoge

namespace wmoge::math {

    [[nodiscard]] constexpr Mat4 to_mat4(const Affine3& m) noexcept {
        return {m.rows[0], m.rows[1], m.rows[2], {0.0f, 0.0f, 0.0f, 1.0f}};
    }

    /** @brief Apply rotation, scale, shear and translation. */
    [[nodiscard]] constexpr Vec3 transform_point(const Affine3& m, const Vec3& point) noexcept {
        const Vec4 p(point, 1.0f);
        return {dot(m.rows[0], p), dot(m.rows[1], p), dot(m.rows[2], p)};
    }

    /** @brief Apply everything except translation. Use normal_matrix for surface normals. */
    [[nodiscard]] constexpr Vec3 transform_vector(const Affine3& m, const Vec3& vector) noexcept {
        return {dot(m.rows[0].xyz(), vector), dot(m.rows[1].xyz(), vector), dot(m.rows[2].xyz(), vector)};
    }

    [[nodiscard]] constexpr f32 determinant(const Affine3& m) noexcept {
        return determinant(m.get_linear());
    }

    /** @brief Return the inverse, or nothing when the determinant is zero, subnormal or not finite. */
    [[nodiscard]] constexpr Optional<Affine3> try_inverse(const Affine3& m) noexcept {
        const auto linear = try_inverse(m.get_linear());
        if (!linear) {
            return {};
        }
        return Affine3(*linear, -(*linear * m.get_translation()));
    }

    /** @brief Invert a transform. Input that try_inverse rejects is a programming error. */
    [[nodiscard]] constexpr Affine3 inverse(const Affine3& m) noexcept {
        const auto result = try_inverse(m);
        WG_ASSERT(result, "Cannot invert a singular transform");
        return result.value_or(Affine3());
    }

    /** @brief Invert a transform that contains only rotation and translation, such as a camera placement. */
    [[nodiscard]] constexpr Affine3 inverse_rigid(const Affine3& m) noexcept {
        const Mat3 linear     = m.get_linear();
        const Mat3 transposed = transpose(linear);
        WG_ASSERT(is_near(linear * transposed, Mat3(), 1e-3f), "The transform contains scale or shear");
        return {transposed, -(transposed * m.get_translation())};
    }

    [[nodiscard]] constexpr Mat3 normal_matrix(const Affine3& m) noexcept {
        return normal_matrix(m.get_linear());
    }

    [[nodiscard]] constexpr bool is_near(const Affine3& a, const Affine3& b, f32 tolerance) noexcept {
        return is_near(a.rows[0], b.rows[0], tolerance) && is_near(a.rows[1], b.rows[1], tolerance)
               && is_near(a.rows[2], b.rows[2], tolerance);
    }

} // namespace wmoge::math
