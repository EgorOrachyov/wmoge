// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../passes/frame_build_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include "debug_draw_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Draw what the renderer knows about a scene into the shapes of this scene, as the menu selects. */
    [[nodiscard]] DebugShapes update_scene_shapes(const FrameBuild& frame) noexcept;

} // namespace wmoge::render::detail

#endif
