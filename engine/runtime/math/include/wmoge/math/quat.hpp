// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/math/mat.hpp>

namespace wmoge {

    /** @brief Hamilton quaternion. Unit quaternions represent rotations. */
    struct Quat {
        constexpr Quat() noexcept = default;
        constexpr Quat(f32 in_x, f32 in_y, f32 in_z, f32 in_w) noexcept
            : x(in_x),
              y(in_y),
              z(in_z),
              w(in_w) {}

        constexpr bool operator==(const Quat&) const noexcept = default;

        f32 x = 0.0f;
        f32 y = 0.0f;
        f32 z = 0.0f;
        f32 w = 1.0f;
    };

    static_assert(sizeof(Quat) == 16 && alignof(Quat) == 4 && offsetof(Quat, w) == 12);
    static_assert(std::is_trivially_copyable_v<Quat> && std::is_standard_layout_v<Quat>);

    /** @brief Angles in radians for authoring and input, composed as Ry * Rx * Rz. */
    struct EulerAngles {
        constexpr bool operator==(const EulerAngles&) const noexcept = default;

        f32 pitch = 0.0f; ///< Rotation about X.
        f32 yaw   = 0.0f; ///< Rotation about Y.
        f32 roll  = 0.0f; ///< Rotation about Z.
    };

    static_assert(sizeof(EulerAngles) == 12 && std::is_trivially_copyable_v<EulerAngles>);

    /** @brief Compose rotations. The right operand applies first. */
    [[nodiscard]] constexpr Quat operator*(const Quat& lhs, const Quat& rhs) noexcept {
        return {
            lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
            lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
            lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
            lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z,
        };
    }

} // namespace wmoge

namespace wmoge::math {

    [[nodiscard]] constexpr f32 dot(const Quat& a, const Quat& b) noexcept {
        return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    }

    /** @brief Inverse rotation of a unit quaternion. */
    [[nodiscard]] constexpr Quat conjugate(const Quat& q) noexcept {
        return {-q.x, -q.y, -q.z, q.w};
    }

    namespace detail {

        [[nodiscard]] constexpr bool is_unit(const Quat& q) noexcept {
            return math::is_near(math::dot(q, q), 1.0f, 1e-3f);
        }

    } // namespace detail

    [[nodiscard]] WG_ENGINE_API Optional<Quat> try_normalize(const Quat& q) noexcept;

    /** @brief Remove drift after accumulating products. Degenerate input is a programming error. */
    [[nodiscard]] WG_ENGINE_API Quat normalize(const Quat& q) noexcept;

    /** @brief Rotate counterclockwise around a unit axis that points at the viewer. */
    [[nodiscard]] WG_ENGINE_API Quat from_axis_angle(const Vec3& axis, f32 radians) noexcept;

    [[nodiscard]] WG_ENGINE_API Quat from_euler(const EulerAngles& angles) noexcept;

    /** @brief Extract angles with pitch within a quarter turn. Roll is zero when yaw and roll coincide. */
    [[nodiscard]] WG_ENGINE_API EulerAngles to_euler(const Quat& q) noexcept;

    /** @brief Map -Z to forward and keep +Y toward up. The directions must be nonzero and not parallel. */
    [[nodiscard]] WG_ENGINE_API Quat look_rotation(const Vec3& forward, const Vec3& up) noexcept;

    /** @brief Convert an orthonormal matrix without mirroring. */
    [[nodiscard]] WG_ENGINE_API Quat to_quat(const Mat3& m) noexcept;

    /** @brief Interpolate along the shortest path with a slightly uneven speed. */
    [[nodiscard]] WG_ENGINE_API Quat nlerp(const Quat& a, const Quat& b, f32 t) noexcept;

    /** @brief Interpolate along the shortest path at constant speed. */
    [[nodiscard]] WG_ENGINE_API Quat slerp(const Quat& a, const Quat& b, f32 t) noexcept;

    [[nodiscard]] constexpr Vec3 rotate(const Quat& q, const Vec3& v) noexcept {
        WG_ASSERT(detail::is_unit(q), "Rotations require a unit quaternion");
        const Vec3 axis(q.x, q.y, q.z);
        const Vec3 t = cross(axis, v) * 2.0f;
        return v + t * q.w + cross(axis, t);
    }

    [[nodiscard]] constexpr Mat3 to_mat3(const Quat& q) noexcept {
        WG_ASSERT(detail::is_unit(q), "Rotations require a unit quaternion");
        const f32 x2 = q.x + q.x;
        const f32 y2 = q.y + q.y;
        const f32 z2 = q.z + q.z;
        return {
            {1.0f - q.y * y2 - q.z * z2, q.x * y2 - q.w * z2, q.x * z2 + q.w * y2},
            {q.x * y2 + q.w * z2, 1.0f - q.x * x2 - q.z * z2, q.y * z2 - q.w * x2},
            {q.x * z2 - q.w * y2, q.y * z2 + q.w * x2, 1.0f - q.x * x2 - q.y * y2},
        };
    }

    [[nodiscard]] constexpr bool is_near(const Quat& a, const Quat& b, f32 tolerance) noexcept {
        return is_near(a.x, b.x, tolerance) && is_near(a.y, b.y, tolerance) && is_near(a.z, b.z, tolerance)
               && is_near(a.w, b.w, tolerance);
    }

    /** @brief Compare rotations per component, treating q and -q as equal. */
    [[nodiscard]] constexpr bool is_same_rotation(const Quat& a, const Quat& b, f32 tolerance) noexcept {
        return is_near(a, b, tolerance) || is_near(a, Quat(-b.x, -b.y, -b.z, -b.w), tolerance);
    }

} // namespace wmoge::math
