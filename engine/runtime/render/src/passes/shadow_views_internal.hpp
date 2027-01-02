// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/shadow_cache_internal.hpp"

#include <wmoge/engine/shaders/scene.generated.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/math/mat.hpp>
#include <wmoge/render/render_types.hpp>

namespace wmoge::render::detail {

    enum class ShadowObjects : u8 {
        All,
        Static,
        Moving,
    };

    /** @brief View of a light for which objects are selected and drawn. */
    struct ShadowView {
        Mat4          clip_from_world;
        Frustum       frustum;
        f32           texel_size = 0.0f; ///< Meters. At a distance of one meter for point and spot lights.
        ShadowObjects objects    = ShadowObjects::All;
    };

    /** @brief Return the number of tiles that the shadow of a light needs. */
    [[nodiscard]] constexpr u32 get_side_count(LightType type) noexcept {
        return type == LightType::Point ? ShadowCache::MAX_SIDES : 1;
    }

    /** @brief Axes of a light, derived from its direction. */
    struct LightAxes {
        Vec3 right;
        Vec3 up;
        Vec3 forward;
    };

    [[nodiscard]] LightAxes get_light_axes(const Vec3& direction, const Vec3& up) noexcept;

    /**
     * @brief View of one side of a point or spot light.
     * @param side Always zero for spot lights. The order is also in shadows.hlsl.
     * @param size Texels per side of the tile.
     */
    [[nodiscard]] ShadowView make_light_view(const LightDesc& light, u32 side, u32 size) noexcept;

    /** @brief Lens and place of the camera that looks at cascades. */
    struct CascadeCamera {
        Vec3 position;
        Vec3 forward;
        f32  tangent = 1.0f; ///< Of the angle between the view direction and a corner of the image.
    };

    /** @brief Return the bounds of the part of the view between two distances. */
    [[nodiscard]] Sphere get_cascade_bounds(const CascadeCamera& camera, f32 begin, f32 end) noexcept;

    /** @brief Return the distance at which a cascade ends. */
    [[nodiscard]] f32 get_cascade_end(u32 cascade, u32 cascade_count, f32 shadow_distance) noexcept;

    /**
     * @brief View of the directional light around a sphere. It moves only by whole texels, so borders do not flicker.
     * @param direction Unit vector in which the light travels.
     */
    [[nodiscard]] ShadowView make_cascade_view(const Sphere& bounds, const Vec3& direction, u32 size) noexcept;

    /** @brief Entry for shaders. */
    [[nodiscard]] shaders::scene::ShadowTile
    make_shadow_tile(const ShadowView& view, const AtlasTile& tile, u32 atlas_size) noexcept;

} // namespace wmoge::render::detail
