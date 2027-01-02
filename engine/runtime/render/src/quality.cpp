// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "quality_internal.hpp"

namespace wmoge::render::detail {

    u32 get_shadow_sample_count(Quality quality) noexcept {
        constexpr u32 COUNTS[] = {2, 4, 8};
        return COUNTS[static_cast<usize>(quality)];
    }

    AmbientOcclusionQuality get_ambient_occlusion_quality(Quality quality) noexcept {
        switch (quality) {
            case Quality::Low:
                return {.slice_count = 1, .step_count = 3};
            case Quality::Medium:
                return {.slice_count = 2, .step_count = 3};
            case Quality::High:
                break;
        }

        return {.slice_count = 3, .step_count = 5};
    }

    u32 get_reflection_step_count(Quality quality) noexcept {
        constexpr u32 COUNTS[] = {0, 32, 64};
        return COUNTS[static_cast<usize>(quality)];
    }

    u32 get_cloud_step_count(Quality quality) noexcept {
        constexpr u32 COUNTS[] = {24, 40, 64};
        return COUNTS[static_cast<usize>(quality)];
    }

    Vec3u get_fog_grid_size(Quality quality) noexcept {
        constexpr Vec3u SIZES[] = {{80, 45, 48}, {120, 68, 56}, {160, 90, 64}};
        return SIZES[static_cast<usize>(quality)];
    }

} // namespace wmoge::render::detail
