// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/math/affine.hpp>

#include <limits>

namespace wmoge {

    /** @brief Axis-aligned box. The default is empty, so merging needs no special case. */
    struct Aabb {
        constexpr bool operator==(const Aabb&) const noexcept = default;

        [[nodiscard]] constexpr bool is_empty() const noexcept {
            return min.x > max.x || min.y > max.y || min.z > max.z;
        }

        Vec3 min{std::numeric_limits<f32>::infinity()};
        Vec3 max{-std::numeric_limits<f32>::infinity()};
    };

    /** @brief Ball around a center. */
    struct Sphere {
        constexpr bool operator==(const Sphere&) const noexcept = default;

        Vec3 center;
        f32  radius = 0.0f; ///< Nonnegative.
    };

    /** @brief Points with dot(normal, p) + distance equal to zero. */
    struct Plane {
        constexpr bool operator==(const Plane&) const noexcept = default;

        Vec3 normal{0.0f, 1.0f, 0.0f}; ///< Unit vector toward positive distances.
        f32  distance = 0.0f;          ///< Signed distance of the world origin.
    };

    /** @brief Half-line used by intersection queries. */
    struct Ray {
        constexpr bool operator==(const Ray&) const noexcept = default;

        Vec3 origin;
        Vec3 direction{0.0f, 0.0f, -1.0f}; ///< Unit vector.
    };

    /** @brief Convex clip volume with inward normals. */
    struct Frustum {
        constexpr bool operator==(const Frustum&) const noexcept = default;

        Plane planes[6]; ///< Left, right, bottom, top, near and far.
    };

    static_assert(sizeof(Aabb) == 24 && sizeof(Sphere) == 16 && sizeof(Plane) == 16 && sizeof(Ray) == 24);
    static_assert(sizeof(Frustum) == 96 && offsetof(Aabb, max) == 12 && offsetof(Plane, distance) == 12);
    static_assert(std::is_trivially_copyable_v<Aabb> && std::is_standard_layout_v<Aabb>);
    static_assert(std::is_trivially_copyable_v<Sphere> && std::is_standard_layout_v<Sphere>);
    static_assert(std::is_trivially_copyable_v<Plane> && std::is_standard_layout_v<Plane>);
    static_assert(std::is_trivially_copyable_v<Ray> && std::is_standard_layout_v<Ray>);
    static_assert(std::is_trivially_copyable_v<Frustum> && std::is_standard_layout_v<Frustum>);

} // namespace wmoge

namespace wmoge::math {

    [[nodiscard]] constexpr f32 signed_distance(const Plane& plane, const Vec3& point) noexcept {
        return dot(plane.normal, point) + plane.distance;
    }

    [[nodiscard]] constexpr Aabb merge(const Aabb& box, const Vec3& point) noexcept {
        return {min(box.min, point), max(box.max, point)};
    }

    [[nodiscard]] constexpr Aabb merge(const Aabb& a, const Aabb& b) noexcept {
        return {min(a.min, b.min), max(a.max, b.max)};
    }

    /** @brief Return the smallest sphere around both inputs, up to rounding. */
    [[nodiscard]] WG_ENGINE_API Sphere merge(const Sphere& a, const Sphere& b) noexcept;

    [[nodiscard]] constexpr bool contains(const Aabb& box, const Vec3& point) noexcept {
        return point.x >= box.min.x && point.x <= box.max.x && point.y >= box.min.y && point.y <= box.max.y
               && point.z >= box.min.z && point.z <= box.max.z;
    }

    /** @brief Every box contains an empty one. */
    [[nodiscard]] constexpr bool contains(const Aabb& outer, const Aabb& inner) noexcept {
        return inner.is_empty() || (contains(outer, inner.min) && contains(outer, inner.max));
    }

    [[nodiscard]] constexpr bool contains(const Sphere& sphere, const Vec3& point) noexcept {
        return length_squared(point - sphere.center) <= sphere.radius * sphere.radius;
    }

    /** @brief Return the box that encloses the transformed box. Empty input gives the default empty box. */
    [[nodiscard]] constexpr Aabb transform_aabb(const Affine3& m, const Aabb& box) noexcept {
        if (box.is_empty()) {
            return {};
        }

        // Arvo, "Transforming Axis-Aligned Bounding Boxes", Graphics Gems, 1990.
        const Mat3 columns     = transpose(m.get_linear());
        const Vec3 translation = m.get_translation();
        const Vec3 x0          = columns.rows[0] * box.min.x;
        const Vec3 x1          = columns.rows[0] * box.max.x;
        const Vec3 y0          = columns.rows[1] * box.min.y;
        const Vec3 y1          = columns.rows[1] * box.max.y;
        const Vec3 z0          = columns.rows[2] * box.min.z;
        const Vec3 z1          = columns.rows[2] * box.max.z;
        return {
            min(x0, x1) + min(y0, y1) + min(z0, z1) + translation,
            max(x0, x1) + max(y0, y1) + max(z0, z1) + translation,
        };
    }

    /** @brief Return an enclosing sphere, exact without shear. */
    [[nodiscard]] WG_ENGINE_API Sphere transform_sphere(const Affine3& m, const Sphere& sphere) noexcept;

    /** @brief Extract planes in the source space of a clip matrix. An infinite far plane accepts everything. */
    [[nodiscard]] WG_ENGINE_API Frustum extract_frustum(const Mat4& clip_from_source) noexcept;

} // namespace wmoge::math
