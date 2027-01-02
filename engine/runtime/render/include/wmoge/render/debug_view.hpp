// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/fixed_string.hpp>
    #include <wmoge/core/string_view.hpp>
    #include <wmoge/core/types.hpp>

namespace wmoge::render {

    /** @brief Image that replaces the normal one. The numbers are also in `debug_view_cs.hlsl`. */
    enum class DebugView : u8 {
        None,
        BaseColor,
        Normal,
        Roughness,
        Metallic,
        Specular,
        Occlusion,
        Emission,
        ShadingModel,
        Instance,
        DrawSet, ///< Objects that share their draws have the same color.
        Motion,
        Depth,
        DirectLight,
        IndirectLight,
        ShadowCascades,  ///< Each cascade has its own color.
        LightsPerCell,   ///< From blue for one light to red for many.
        Focus,           ///< Blue behind the focus, red in front of it.
        ProbeLight,      ///< Light that a white surface gets from probes.
        Cubemaps,        ///< As if everything was a perfect mirror.
        Fog,             ///< Light that the air adds.
        Clouds,          ///< With their shadow on the ground. Parts without any sky are red.
        ReflectedSky,    ///< In all directions, from sharp at the top to rough at the bottom.
        RejectedHistory, ///< Red where TAA does not use the last image.
        Histogram,       ///< Brightness of the image, if the exposure is automatic.
        Overdraw,        ///< Pixels that are drawn often are bright.
        Wireframe,
        Texture, ///< One texture of the frame, selected by name.
        Count,
    };

    [[nodiscard]] constexpr StringView to_string(DebugView view) noexcept {
        constexpr StringView NAMES[] = {
            "Off",
            "Base color",
            "Normal",
            "Roughness",
            "Metallic",
            "Specular",
            "Occlusion",
            "Emission",
            "Shading model",
            "Instance",
            "Draw set",
            "Motion",
            "Depth",
            "Direct light",
            "Indirect light",
            "Shadow cascades",
            "Lights per cell",
            "Focus",
            "Probe light",
            "Cubemaps",
            "Fog",
            "Clouds and sky",
            "Reflected sky",
            "Rejected history",
            "Histogram",
            "Overdraw",
            "Wireframe",
            "Texture",
        };
        static_assert(sizeof(NAMES) / sizeof(StringView) == static_cast<usize>(DebugView::Count));
        return view < DebugView::Count ? NAMES[static_cast<usize>(view)] : StringView("?");
    }

    enum class DebugChannel : u8 {
        Color,
        Red,
        Green,
        Blue,
        Alpha,
        Count,
    };

    [[nodiscard]] constexpr StringView to_string(DebugChannel channel) noexcept {
        constexpr StringView NAMES[] = {"Color", "Red", "Green", "Blue", "Alpha"};
        return channel < DebugChannel::Count ? NAMES[static_cast<usize>(channel)] : StringView("?");
    }

    /** @brief What the last main renderer selected. The numbers of the GPU arrive a few frames later. */
    struct VisibilityCounters {
        u32 visible_instances = 0;
        u32 hidden_instances  = 0; ///< In the view but behind others.
        u32 draw_commands     = 0;
        u64 triangles         = 0;
    };

    /** @brief Point and spot lights in the last frame of the last main renderer. */
    struct LightCounters {
        u32 lights         = 0; ///< In the scene.
        u32 visible        = 0;
        u32 dropped        = 0; ///< In the view, but too many.
        u32 with_shadow    = 0;
        u32 waiting        = 0; ///< Dark until their shadow is drawn.
        u32 without_space  = 0; ///< Shine without their shadow, because the atlas is full.
        u32 updated_lights = 0; ///< Shadows drawn in this frame.
        u32 updated_static = 0; ///< Those of them that also draw their static objects.
        u32 updated_tiles  = 0;
        u32 tiles          = 0;
        f32 used_space     = 0.0f; ///< Part of the atlas.
    };

    /** @brief Effects drawn in the last frame of the last main renderer. */
    struct EffectCounters {
        u32 decals         = 0;
        u32 dropped_decals = 0; ///< In the view, but too many.
        u32 fake_lights    = 0;
        u32 flares         = 0; ///< Without sparkles, which only the GPU counts.
    };

    struct DebugViewDesc {
        DebugView       view        = DebugView::None;
        f32             depth_range = 50.0f; ///< Meters. White in the view of the depth.
        FixedString<31> texture;             ///< Name in the render graph, such as "light".
        u32             mip     = 0;
        DebugChannel    channel = DebugChannel::Color;
        f32             minimum = 0.0f; ///< Shown as black.
        f32             maximum = 1.0f; ///< Shown as white.

        bool culls_on_cpu      = false; ///< Reference for culling on the GPU. Hides nothing behind other objects.
        bool is_culling_frozen = false; ///< Keep the view for culling while the camera moves on.
    };

} // namespace wmoge::render

#endif
