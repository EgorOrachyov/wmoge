// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "quality_internal.hpp"

namespace wmoge::render::detail {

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

} // namespace wmoge::render::detail
