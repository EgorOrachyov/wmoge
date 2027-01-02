// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/geometry.hpp>

#include <cmath>
#include <limits>
#include <utility>

namespace wmoge::math {

    /** @brief Touching boundaries overlap. An empty box overlaps nothing. */
    [[nodiscard]] constexpr bool overlaps(const Aabb& a, const Aabb& b) noexcept {
        return !a.is_empty() && !b.is_empty() && a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y
               && b.min.y <= a.max.y && a.min.z <= b.max.z && b.min.z <= a.max.z;
    }

    [[nodiscard]] constexpr bool overlaps(const Sphere& a, const Sphere& b) noexcept {
        const f32 reach = a.radius + b.radius;
        return length_squared(b.center - a.center) <= reach * reach;
    }

    [[nodiscard]] constexpr bool overlaps(const Aabb& box, const Sphere& sphere) noexcept {
        return !box.is_empty() && contains(sphere, clamp(sphere.center, box.min, box.max));
    }

    /** @brief Conservative test that can accept boxes outside near a corner. */
    [[nodiscard]] constexpr bool overlaps(const Frustum& frustum, const Aabb& box) noexcept {
        if (box.is_empty()) {
            return false;
        }

        for (const Plane& plane : frustum.planes) {
            const Vec3 farthest(
                plane.normal.x >= 0.0f ? box.max.x : box.min.x,
                plane.normal.y >= 0.0f ? box.max.y : box.min.y,
                plane.normal.z >= 0.0f ? box.max.z : box.min.z
            );
            if (signed_distance(plane, farthest) < 0.0f) {
                return false;
            }
        }
        return true;
    }

    /** @brief Conservative test that can accept spheres outside near a corner. */
    [[nodiscard]] constexpr bool overlaps(const Frustum& frustum, const Sphere& sphere) noexcept {
        for (const Plane& plane : frustum.planes) {
            if (signed_distance(plane, sphere.center) < -sphere.radius) {
                return false;
            }
        }
        return true;
    }

    /** @brief Return the nearest nonnegative distance along the ray, from either side of the plane. */
    [[nodiscard]] constexpr Optional<f32> intersect(const Ray& ray, const Plane& plane) noexcept {
        WG_ASSERT(detail::is_unit(ray.direction), "The ray direction must be a unit vector");
        const f32 start = signed_distance(plane, ray.origin);
        if (start == 0.0f) {
            return 0.0f;
        }

        const f32 speed = dot(plane.normal, ray.direction);
        if (speed == 0.0f || (start > 0.0f) == (speed > 0.0f)) {
            return {};
        }

        const f32 distance = -start / speed;
        return distance <= (std::numeric_limits<f32>::max)() ? Optional<f32>(distance) : Optional<f32>();
    }

    /** @brief Return the nearest nonnegative distance along the ray, zero when it starts inside. */
    [[nodiscard]] constexpr Optional<f32> intersect(const Ray& ray, const Aabb& box) noexcept {
        WG_ASSERT(detail::is_unit(ray.direction), "The ray direction must be a unit vector");
        if (box.is_empty()) {
            return {};
        }

        f32 enter = 0.0f;
        f32 leave = std::numeric_limits<f32>::infinity();
        for (usize i = 0; i < 3; ++i) {
            const f32 origin    = ray.origin[i];
            const f32 direction = ray.direction[i];
            if (direction == 0.0f) {
                if (origin < box.min[i] || origin > box.max[i]) {
                    return {};
                }
                continue;
            }

            f32 first  = (box.min[i] - origin) / direction;
            f32 second = (box.max[i] - origin) / direction;
            if (first > second) {
                std::swap(first, second);
            }

            enter = first > enter ? first : enter;
            leave = second < leave ? second : leave;
            if (enter > leave) {
                return {};
            }
        }
        return enter;
    }

    /** @brief Return the nearest nonnegative distance along the ray, zero when it starts inside. */
    [[nodiscard]] inline Optional<f32> intersect(const Ray& ray, const Sphere& sphere) noexcept {
        WG_ASSERT(detail::is_unit(ray.direction), "The ray direction must be a unit vector");
        if (contains(sphere, ray.origin)) {
            return 0.0f;
        }

        const Vec3 offset  = sphere.center - ray.origin;
        const f32  nearest = dot(offset, ray.direction);
        if (nearest < 0.0f) {
            return {};
        }

        // Measuring from the nearest point avoids cancellation for distant spheres.
        const f32 remaining = sphere.radius * sphere.radius - length_squared(offset - ray.direction * nearest);
        if (remaining < 0.0f) {
            return {};
        }
        return std::fmax(nearest - std::sqrt(remaining), 0.0f);
    }

    /** @brief Test both sides of a triangle. A ray in its plane or a degenerate triangle gives no result. */
    [[nodiscard]] constexpr Optional<f32>
    intersect_triangle(const Ray& ray, const Vec3& a, const Vec3& b, const Vec3& c) noexcept {
        WG_ASSERT(detail::is_unit(ray.direction), "The ray direction must be a unit vector");
        // Moller and Trumbore, "Fast, Minimum Storage Ray/Triangle Intersection", 1997.
        const Vec3 ab          = b - a;
        const Vec3 ac          = c - a;
        const Vec3 p           = cross(ray.direction, ac);
        const f32  determinant = dot(ab, p);
        if (!detail::is_normal(determinant)) {
            return {};
        }

        const f32  scale  = 1.0f / determinant;
        const Vec3 offset = ray.origin - a;
        const f32  u      = dot(offset, p) * scale;
        if (u < 0.0f || u > 1.0f) {
            return {};
        }

        const Vec3 q = cross(offset, ab);
        const f32  v = dot(ray.direction, q) * scale;
        if (v < 0.0f || u + v > 1.0f) {
            return {};
        }

        const f32 distance = dot(ac, q) * scale;
        return distance >= 0.0f ? Optional<f32>(distance) : Optional<f32>();
    }

} // namespace wmoge::math
