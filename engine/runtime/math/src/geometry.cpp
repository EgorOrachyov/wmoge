// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/geometry.hpp>

#include <cmath>

namespace wmoge::math {

    namespace {

        Plane make_plane(const Vec4& coefficients) noexcept {
            const Vec3 normal  = coefficients.xyz();
            const f32  squared = length_squared(normal);
            if (!detail::is_normal(squared)) {
                return {normal, coefficients.w};
            }

            const f32 scale = 1.0f / std::sqrt(squared);
            return {normal * scale, coefficients.w * scale};
        }

    } // namespace

    Sphere merge(const Sphere& a, const Sphere& b) noexcept {
        const Vec3 offset = b.center - a.center;
        const f32  gap    = length(offset);
        if (gap + b.radius <= a.radius) {
            return a;
        }

        if (gap + a.radius <= b.radius) {
            return b;
        }

        const f32 radius = (gap + a.radius + b.radius) * 0.5f;
        return {a.center + offset * ((radius - a.radius) / gap), radius};
    }

    Sphere transform_sphere(const Affine3& m, const Sphere& sphere) noexcept {
        // The largest absolute row sum of the Gram matrix bounds the squared scale in every direction.
        const Mat3 columns = transpose(m.get_linear());
        f32        squared = 0.0f;
        for (const Vec3& a : columns.rows) {
            f32 sum = 0.0f;
            for (const Vec3& b : columns.rows) {
                sum += std::abs(dot(a, b));
            }
            squared = std::fmax(squared, sum);
        }
        return {transform_point(m, sphere.center), sphere.radius * std::sqrt(squared)};
    }

    // Gribb and Hartmann, "Fast Extraction of Viewing Frustum Planes", 2001, with reversed depth.
    Frustum extract_frustum(const Mat4& clip_from_source) noexcept {
        const Vec4& x = clip_from_source.rows[0];
        const Vec4& y = clip_from_source.rows[1];
        const Vec4& z = clip_from_source.rows[2];
        const Vec4& w = clip_from_source.rows[3];
        return {{
            make_plane(w + x),
            make_plane(w - x),
            make_plane(w + y),
            make_plane(w - y),
            make_plane(w - z),
            make_plane(z),
        }};
    }

} // namespace wmoge::math
