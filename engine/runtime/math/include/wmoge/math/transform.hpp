// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/quat.hpp>

namespace wmoge {

    /** @brief Local placement that applies scale, rotation and translation in this order. Compose as Affine3. */
    struct Transform {
        constexpr bool operator==(const Transform&) const noexcept = default;

        Vec3 translation;             ///< Offset in meters.
        Quat rotation;                ///< Unit quaternion.
        Vec3 scale{1.0f, 1.0f, 1.0f}; ///< Factors along the local axes. Negative values mirror.
    };

    static_assert(sizeof(Transform) == 40 && alignof(Transform) == 4);
    static_assert(offsetof(Transform, rotation) == 12 && offsetof(Transform, scale) == 28);
    static_assert(std::is_trivially_copyable_v<Transform> && std::is_standard_layout_v<Transform>);

} // namespace wmoge

namespace wmoge::math {

    [[nodiscard]] constexpr Affine3 to_affine(const Transform& transform) noexcept {
        const Mat3 rotation = to_mat3(transform.rotation);
        return {
            Mat3(
                rotation.rows[0] * transform.scale,
                rotation.rows[1] * transform.scale,
                rotation.rows[2] * transform.scale
            ),
            transform.translation,
        };
    }

    /**
     * @brief Recover a placement, reporting mirroring as a negative X scale.
     * @param max_shear Largest accepted cosine between scaled axes, zero for perpendicular axes.
     * @return Nothing for singular input or excessive shear.
     */
    [[nodiscard]] WG_ENGINE_API Optional<Transform> try_decompose(const Affine3& m, f32 max_shear) noexcept;

    /**
     * @brief Return the placement of a child in the space that contains its parent.
     * Shear is removed. It results from parents that scale a rotated child unevenly.
     */
    [[nodiscard]] WG_ENGINE_API Transform combine(const Transform& parent, const Transform& local) noexcept;

    /** @brief Blend translation and scale linearly and rotation spherically. */
    [[nodiscard]] WG_ENGINE_API Transform interpolate(const Transform& a, const Transform& b, f32 t) noexcept;

} // namespace wmoge::math
