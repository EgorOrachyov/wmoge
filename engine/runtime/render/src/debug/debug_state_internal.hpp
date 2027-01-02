// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/containers/fixed_array.hpp>
    #include <wmoge/rdg/resources.hpp>
    #include <wmoge/render/debug_view.hpp>
    #include <wmoge/render/post_process.generated.hpp>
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
        bool                shows_bounds  = false;
        bool                shows_lights  = false;
        bool                shows_effects = false;
        bool                shows_probes  = false;
        bool                shows_fog     = false;

        // Written by the last main renderer of the frame.
        FixedArray<DebugTexture, 64> textures;
        VisibilityCounters           visibility;
        LightCounters                lights;
        EffectCounters               effects;
    };

    /** @brief Show the tweakables of one effect. Each function is next to its tweakables. */
    void draw_view_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_light_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_baked_light_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_reflection_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_sky_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_cloud_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_sky_cubemap_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_fog_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_decal_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_fake_light_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_focus_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_flare_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_shadow_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_visibility_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_taa_tuning(debug_ui::DebugPanel& panel) noexcept;
    void draw_exposure_tuning(debug_ui::DebugPanel& panel) noexcept;

} // namespace wmoge::render::detail

#endif
