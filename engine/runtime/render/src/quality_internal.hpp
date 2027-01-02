// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>

namespace wmoge::render::detail {

    /** @brief Cost of ambient occlusion. */
    struct AmbientOcclusionQuality {
        u32 slice_count = 0; ///< Directions per pixel.
        u32 step_count  = 0; ///< Samples on each side of a slice.
    };

    /** @brief Return the number of rotated samples for each shadow of a pixel. */
    [[nodiscard]] u32 get_shadow_sample_count(Quality quality) noexcept;

    [[nodiscard]] AmbientOcclusionQuality get_ambient_occlusion_quality(Quality quality) noexcept;

    /** @brief Return the longest way of a reflected ray through the image, or zero to use only cubemaps. */
    [[nodiscard]] u32 get_reflection_step_count(Quality quality) noexcept;

    /** @brief Return the number of samples along each ray through the clouds. */
    [[nodiscard]] u32 get_cloud_step_count(Quality quality) noexcept;

    /** @brief Return the number of cells of the fog grid. */
    [[nodiscard]] Vec3u get_fog_grid_size(Quality quality) noexcept;

} // namespace wmoge::render::detail
