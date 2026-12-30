// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/math/transform.hpp>

#include <cmath>

namespace wmoge::math {

    Optional<Transform> try_decompose(const Affine3& m, f32 max_shear) noexcept {
        const Mat3 linear = m.get_linear();
        const f32  volume = determinant(linear);
        if (!detail::is_normal(volume)) {
            return {};
        }

        const Mat3 axes = transpose(linear);
        const auto x    = try_normalize(axes.rows[0]);
        const auto y    = try_normalize(axes.rows[1]);
        const auto z    = try_normalize(axes.rows[2]);
        if (!x || !y || !z) {
            return {};
        }

        const f32 shear = std::fmax(std::fmax(std::abs(dot(*x, *y)), std::abs(dot(*y, *z))), std::abs(dot(*z, *x)));
        if (shear > max_shear) {
            return {};
        }

        // Rebuild perpendicular axes, so accepted shear cannot distort the rotation.
        const f32  sign = volume < 0.0f ? -1.0f : 1.0f;
        const auto up   = try_normalize(*y - *z * dot(*y, *z));
        if (!up) {
            return {};
        }

        return Transform{
            .translation = m.get_translation(),
            .rotation    = to_quat(transpose(Mat3(cross(*up, *z), *up, *z))),
            .scale       = {length(axes.rows[0]) * sign, length(axes.rows[1]), length(axes.rows[2])},
        };
    }

    Transform interpolate(const Transform& a, const Transform& b, f32 t) noexcept {
        return {
            .translation = lerp(a.translation, b.translation, t),
            .rotation    = slerp(a.rotation, b.rotation, t),
            .scale       = lerp(a.scale, b.scale, t),
        };
    }

} // namespace wmoge::math
