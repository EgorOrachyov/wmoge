// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/vec.hpp>

namespace wmoge {

    /** @brief Row-major 3x3 matrix applied to column vectors. */
    struct Mat3 {
        constexpr Mat3() noexcept = default;
        constexpr Mat3(const Vec3& row0, const Vec3& row1, const Vec3& row2) noexcept
            : rows{row0, row1, row2} {}

        constexpr bool operator==(const Mat3&) const noexcept = default;

        [[nodiscard]] constexpr Vec3& operator[](usize index) noexcept {
            WG_VERIFY(index < 3);
            return rows[index];
        }

        [[nodiscard]] constexpr const Vec3& operator[](usize index) const noexcept {
            WG_VERIFY(index < 3);
            return rows[index];
        }

        Vec3 rows[3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    };

    /** @brief Row-major 4x4 matrix applied to column vectors. */
    struct Mat4 {
        constexpr Mat4() noexcept = default;
        constexpr Mat4(const Vec4& row0, const Vec4& row1, const Vec4& row2, const Vec4& row3) noexcept
            : rows{row0, row1, row2, row3} {}

        constexpr bool operator==(const Mat4&) const noexcept = default;

        [[nodiscard]] constexpr Vec4& operator[](usize index) noexcept {
            WG_VERIFY(index < 4);
            return rows[index];
        }

        [[nodiscard]] constexpr const Vec4& operator[](usize index) const noexcept {
            WG_VERIFY(index < 4);
            return rows[index];
        }

        Vec4 rows[4] = {
            {1.0f, 0.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 0.0f, 1.0f},
        };
    };

    static_assert(sizeof(Mat3) == 36 && alignof(Mat3) == 4 && sizeof(Mat4) == 64 && alignof(Mat4) == 4);
    static_assert(std::is_trivially_copyable_v<Mat3> && std::is_standard_layout_v<Mat3>);
    static_assert(std::is_trivially_copyable_v<Mat4> && std::is_standard_layout_v<Mat4>);

    [[nodiscard]] constexpr Vec3 operator*(const Mat3& m, const Vec3& v) noexcept {
        return {math::dot(m.rows[0], v), math::dot(m.rows[1], v), math::dot(m.rows[2], v)};
    }

    [[nodiscard]] constexpr Vec4 operator*(const Mat4& m, const Vec4& v) noexcept {
        return {
            math::dot(m.rows[0], v),
            math::dot(m.rows[1], v),
            math::dot(m.rows[2], v),
            math::dot(m.rows[3], v),
        };
    }

    /** @brief Compose transforms. The right operand applies first. */
    [[nodiscard]] constexpr Mat3 operator*(const Mat3& lhs, const Mat3& rhs) noexcept {
        Mat3 result;
        for (usize i = 0; i < 3; ++i) {
            const Vec3& row = lhs.rows[i];
            result.rows[i]  = rhs.rows[0] * row.x + rhs.rows[1] * row.y + rhs.rows[2] * row.z;
        }
        return result;
    }

    /** @brief Compose transforms. The right operand applies first. */
    [[nodiscard]] constexpr Mat4 operator*(const Mat4& lhs, const Mat4& rhs) noexcept {
        Mat4 result;
        for (usize i = 0; i < 4; ++i) {
            const Vec4& row = lhs.rows[i];
            result.rows[i]  = rhs.rows[0] * row.x + rhs.rows[1] * row.y + rhs.rows[2] * row.z + rhs.rows[3] * row.w;
        }
        return result;
    }

} // namespace wmoge

namespace wmoge::math {

    namespace detail {

        /** @brief Matrix of cofactors, which equals the determinant times the inverse transpose. */
        [[nodiscard]] constexpr Mat3 cofactor(const Mat3& m) noexcept {
            return {
                cross(m.rows[1], m.rows[2]),
                cross(m.rows[2], m.rows[0]),
                cross(m.rows[0], m.rows[1]),
            };
        }

        /** @brief Determinant with the adjugate, which equals the determinant times the inverse. */
        struct Adjugate {
            Mat4 matrix;
            f32  determinant = 0.0f;
        };

        [[nodiscard]] constexpr Adjugate adjugate(const Mat4& m) noexcept {
            const Vec4& a = m.rows[0];
            const Vec4& b = m.rows[1];
            const Vec4& c = m.rows[2];
            const Vec4& d = m.rows[3];

            const f32 s0 = a.x * b.y - b.x * a.y;
            const f32 s1 = a.x * b.z - b.x * a.z;
            const f32 s2 = a.x * b.w - b.x * a.w;
            const f32 s3 = a.y * b.z - b.y * a.z;
            const f32 s4 = a.y * b.w - b.y * a.w;
            const f32 s5 = a.z * b.w - b.z * a.w;

            const f32 c0 = c.x * d.y - d.x * c.y;
            const f32 c1 = c.x * d.z - d.x * c.z;
            const f32 c2 = c.x * d.w - d.x * c.w;
            const f32 c3 = c.y * d.z - d.y * c.z;
            const f32 c4 = c.y * d.w - d.y * c.w;
            const f32 c5 = c.z * d.w - d.z * c.w;

            return {
                .matrix =
                    {
                        {b.y * c5 - b.z * c4 + b.w * c3,
                         -a.y * c5 + a.z * c4 - a.w * c3,
                         d.y * s5 - d.z * s4 + d.w * s3,
                         -c.y * s5 + c.z * s4 - c.w * s3},
                        {-b.x * c5 + b.z * c2 - b.w * c1,
                         a.x * c5 - a.z * c2 + a.w * c1,
                         -d.x * s5 + d.z * s2 - d.w * s1,
                         c.x * s5 - c.z * s2 + c.w * s1},
                        {b.x * c4 - b.y * c2 + b.w * c0,
                         -a.x * c4 + a.y * c2 - a.w * c0,
                         d.x * s4 - d.y * s2 + d.w * s0,
                         -c.x * s4 + c.y * s2 - c.w * s0},
                        {-b.x * c3 + b.y * c1 - b.z * c0,
                         a.x * c3 - a.y * c1 + a.z * c0,
                         -d.x * s3 + d.y * s1 - d.z * s0,
                         c.x * s3 - c.y * s1 + c.z * s0},
                    },
                .determinant = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0,
            };
        }

    } // namespace detail

    [[nodiscard]] constexpr Mat3 transpose(const Mat3& m) noexcept {
        return {
            {m.rows[0].x, m.rows[1].x, m.rows[2].x},
            {m.rows[0].y, m.rows[1].y, m.rows[2].y},
            {m.rows[0].z, m.rows[1].z, m.rows[2].z},
        };
    }

    [[nodiscard]] constexpr Mat4 transpose(const Mat4& m) noexcept {
        return {
            {m.rows[0].x, m.rows[1].x, m.rows[2].x, m.rows[3].x},
            {m.rows[0].y, m.rows[1].y, m.rows[2].y, m.rows[3].y},
            {m.rows[0].z, m.rows[1].z, m.rows[2].z, m.rows[3].z},
            {m.rows[0].w, m.rows[1].w, m.rows[2].w, m.rows[3].w},
        };
    }

    [[nodiscard]] constexpr f32 determinant(const Mat3& m) noexcept {
        return dot(m.rows[0], cross(m.rows[1], m.rows[2]));
    }

    [[nodiscard]] constexpr f32 determinant(const Mat4& m) noexcept {
        return detail::adjugate(m).determinant;
    }

    /** @brief Return the inverse, or nothing when the determinant is zero, subnormal or not finite. */
    [[nodiscard]] constexpr Optional<Mat3> try_inverse(const Mat3& m) noexcept {
        const Mat3 cofactor    = detail::cofactor(m);
        const f32  determinant = dot(m.rows[0], cofactor.rows[0]);
        if (!detail::is_normal(determinant)) {
            return {};
        }

        const f32 scale = 1.0f / determinant;
        return transpose(Mat3(cofactor.rows[0] * scale, cofactor.rows[1] * scale, cofactor.rows[2] * scale));
    }

    /** @brief Return the inverse, or nothing when the determinant is zero, subnormal or not finite. */
    [[nodiscard]] constexpr Optional<Mat4> try_inverse(const Mat4& m) noexcept {
        const auto [matrix, determinant] = detail::adjugate(m);
        if (!detail::is_normal(determinant)) {
            return {};
        }

        const f32 scale = 1.0f / determinant;
        return Mat4(matrix.rows[0] * scale, matrix.rows[1] * scale, matrix.rows[2] * scale, matrix.rows[3] * scale);
    }

    /** @brief Invert a matrix. Input that try_inverse rejects is a programming error. */
    [[nodiscard]] constexpr Mat3 inverse(const Mat3& m) noexcept {
        const auto result = try_inverse(m);
        WG_ASSERT(result, "Cannot invert a singular matrix");
        return result.value_or(Mat3());
    }

    /** @brief Invert a matrix. Input that try_inverse rejects is a programming error. */
    [[nodiscard]] constexpr Mat4 inverse(const Mat4& m) noexcept {
        const auto result = try_inverse(m);
        WG_ASSERT(result, "Cannot invert a singular matrix");
        return result.value_or(Mat4());
    }

    /** @brief Matrix that keeps normals facing outward, including under mirroring. Normalize the results. */
    [[nodiscard]] constexpr Mat3 normal_matrix(const Mat3& m) noexcept {
        const Mat3 cofactor = detail::cofactor(m);
        const f32  sign     = dot(m.rows[0], cofactor.rows[0]) < 0.0f ? -1.0f : 1.0f;
        return {cofactor.rows[0] * sign, cofactor.rows[1] * sign, cofactor.rows[2] * sign};
    }

    [[nodiscard]] constexpr bool is_near(const Mat3& a, const Mat3& b, f32 tolerance) noexcept {
        return is_near(a.rows[0], b.rows[0], tolerance) && is_near(a.rows[1], b.rows[1], tolerance)
               && is_near(a.rows[2], b.rows[2], tolerance);
    }

    [[nodiscard]] constexpr bool is_near(const Mat4& a, const Mat4& b, f32 tolerance) noexcept {
        return is_near(a.rows[0], b.rows[0], tolerance) && is_near(a.rows[1], b.rows[1], tolerance)
               && is_near(a.rows[2], b.rows[2], tolerance) && is_near(a.rows[3], b.rows[3], tolerance);
    }

} // namespace wmoge::math
