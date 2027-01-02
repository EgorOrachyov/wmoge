// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/quat.hpp>

#include <cmath>

namespace wmoge::math {

    namespace {

        constexpr Quat scale(const Quat& q, f32 factor) noexcept {
            return {q.x * factor, q.y * factor, q.z * factor, q.w * factor};
        }

        constexpr Quat add(const Quat& a, const Quat& b) noexcept {
            return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
        }

    } // namespace

    Optional<Quat> try_normalize(const Quat& q) noexcept {
        const f32 squared = dot(q, q);
        if (!detail::is_normal(squared)) {
            return {};
        }
        return scale(q, 1.0f / std::sqrt(squared));
    }

    Quat normalize(const Quat& q) noexcept {
        const f32 squared = dot(q, q);
        WG_ASSERT(detail::is_normal(squared), "Cannot normalize a degenerate quaternion");
        return scale(q, 1.0f / std::sqrt(squared));
    }

    Quat from_axis_angle(const Vec3& axis, f32 radians) noexcept {
        WG_ASSERT(detail::is_unit(axis), "The rotation axis must be a unit vector");
        const Vec3 v = axis * std::sin(radians * 0.5f);
        return {v.x, v.y, v.z, std::cos(radians * 0.5f)};
    }

    Quat from_euler(const EulerAngles& angles) noexcept {
        const Quat pitch(std::sin(angles.pitch * 0.5f), 0.0f, 0.0f, std::cos(angles.pitch * 0.5f));
        const Quat yaw(0.0f, std::sin(angles.yaw * 0.5f), 0.0f, std::cos(angles.yaw * 0.5f));
        const Quat roll(0.0f, 0.0f, std::sin(angles.roll * 0.5f), std::cos(angles.roll * 0.5f));
        return yaw * pitch * roll;
    }

    EulerAngles to_euler(const Quat& q) noexcept {
        // Below this cosine, rounding affects separate yaw and roll more than merging them does.
        constexpr f32 MIN_COS_PITCH = 5e-4f;

        const Mat3 m         = to_mat3(q);
        const f32  cos_pitch = std::sqrt(m.rows[1].x * m.rows[1].x + m.rows[1].y * m.rows[1].y);
        const f32  pitch     = std::atan2(-m.rows[1].z, cos_pitch);
        if (cos_pitch < MIN_COS_PITCH) {
            return {.pitch = pitch, .yaw = std::atan2(-m.rows[2].x, m.rows[0].x), .roll = 0.0f};
        }

        return {
            .pitch = pitch,
            .yaw   = std::atan2(m.rows[0].z, m.rows[2].z),
            .roll  = std::atan2(m.rows[1].x, m.rows[1].y),
        };
    }

    Quat look_rotation(const Vec3& forward, const Vec3& up) noexcept {
        const Vec3 z = normalize(-forward);
        const Vec3 x = normalize(cross(normalize(up), z));
        const Vec3 y = cross(z, x);
        return to_quat(transpose(Mat3(x, y, z)));
    }

    Quat to_quat(const Mat3& m) noexcept {
        WG_ASSERT(is_near(m * transpose(m), Mat3(), 1e-3f) && determinant(m) > 0.0f, "The matrix is not a rotation");
        const Vec3& a = m.rows[0];
        const Vec3& b = m.rows[1];
        const Vec3& c = m.rows[2];

        // Divide by the largest component to stay accurate for every rotation.
        Quat q;
        if (a.x + b.y + c.z > 0.0f) {
            q = {c.y - b.z, a.z - c.x, b.x - a.y, 1.0f + a.x + b.y + c.z};
        } else if (a.x > b.y && a.x > c.z) {
            q = {1.0f + a.x - b.y - c.z, a.y + b.x, a.z + c.x, c.y - b.z};
        } else if (b.y > c.z) {
            q = {a.y + b.x, 1.0f - a.x + b.y - c.z, b.z + c.y, a.z - c.x};
        } else {
            q = {a.z + c.x, b.z + c.y, 1.0f - a.x - b.y + c.z, b.x - a.y};
        }
        return normalize(q);
    }

    Quat nlerp(const Quat& a, const Quat& b, f32 t) noexcept {
        WG_ASSERT(detail::is_unit(a) && detail::is_unit(b), "Rotations require a unit quaternion");
        return normalize(add(scale(a, 1.0f - t), scale(b, dot(a, b) < 0.0f ? -t : t)));
    }

    Quat slerp(const Quat& a, const Quat& b, f32 t) noexcept {
        WG_ASSERT(detail::is_unit(a) && detail::is_unit(b), "Rotations require a unit quaternion");
        const f32 cosine = std::abs(dot(a, b));
        if (cosine > 0.9995f) {
            return nlerp(a, b, t);
        }

        const f32 angle = std::acos(cosine);
        const f32 sign  = dot(a, b) < 0.0f ? -1.0f : 1.0f;
        return normalize(add(scale(a, std::sin((1.0f - t) * angle)), scale(b, sign * std::sin(t * angle))));
    }

} // namespace wmoge::math
