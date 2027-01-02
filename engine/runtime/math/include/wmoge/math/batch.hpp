// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/geometry.hpp>

/**
 * Vectorized kernels over packed, unaligned arrays. Lengths must match, which is enforced in every build.
 * An output may be the same range as an input but must not partially overlap it.
 */
namespace wmoge::math {

    WG_ENGINE_API void transform_points(const Affine3& m, Span<const Vec3> points, Span<Vec3> out_points) noexcept;

    /** @brief Return enclosing boxes. Empty boxes stay empty. */
    WG_ENGINE_API void transform_aabbs(const Affine3& m, Span<const Aabb> boxes, Span<Aabb> out_boxes) noexcept;

    /** @brief Compose element pairs. The right operand applies first. */
    WG_ENGINE_API void multiply(Span<const Affine3> lhs, Span<const Affine3> rhs, Span<Affine3> out_products) noexcept;

} // namespace wmoge::math
