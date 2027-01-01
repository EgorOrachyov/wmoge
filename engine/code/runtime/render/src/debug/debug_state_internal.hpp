// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/containers/fixed_array.hpp>
    #include <wmoge/rdg/resources.hpp>
    #include <wmoge/render/debug_view.hpp>
    #include <wmoge/render/render_types.hpp>

namespace wmoge::debug_ui {
    class DebugPanel;
} // namespace wmoge::debug_ui

namespace wmoge::render::detail {

    /** @brief Texture that the viewer can show. */
    struct DebugTexture {
        StringView      name; ///< Literal.
        rdg::TextureRef texture;
        u32             mip_count = 1;
    };

    /** @brief What the panels select and what the renderer reports back. */
    struct DebugState {
        DebugViewDesc       view;
        bool                overrides_image = false;
        PostProcessSettings image; ///< Used instead of the settings of the world.
        bool                shows_bounds = false;

        // Written by the last main renderer of the frame.
        FixedArray<DebugTexture, 64> textures;
        u32                          visible_instances = 0;
        u32                          draw_commands     = 0;
        u64                          triangles         = 0;
    };

    /** @brief Show the tweakables of one effect. Each function is next to its tweakables. */
    void draw_view_tuning(debug_ui::DebugPanel& panel) noexcept;

} // namespace wmoge::render::detail

#endif
