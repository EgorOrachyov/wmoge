// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/entity.hpp>
#include <wmoge/render/post_process.generated.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/world/light_group_names.hpp>

namespace wmoge::simulation {

    /**
     * @brief World data with the scene that shows the world.
     *
     * Set it before the first frame, otherwise existing objects do not appear. Without a scene, nothing is collected.
     */
    struct WorldScene {
        static constexpr StringView NAME = "wmoge.simulation.WorldScene";

        render::RenderScene* scene = nullptr;
    };

    /** @brief World data that selects the camera to draw. */
    struct ActiveCamera {
        static constexpr StringView NAME = "wmoge.simulation.ActiveCamera";

        ecs::Entity entity;         ///< Has the component Camera.
        bool        is_cut = false; ///< Set it after the camera jumped. Changing the entity has the same effect.
    };

    /** @brief Current light of the lamps of one group. */
    struct LightGroupLook {
        StringId group;
        Color    color      = {1.0f, 1.0f, 1.0f}; ///< Multiplies the color of each lamp.
        f32      brightness = 1.0f;               ///< Zero switches the group off.
    };

    /** @brief World data with light and look where nothing else is set. */
    struct WorldLook {
        static constexpr StringView NAME = "wmoge.simulation.WorldLook";

        render::Environment         environment;
        render::PostProcessSettings post_process; ///< Volumes change it.

        /** @brief Groups that have been changed. Use the functions below. */
        FixedArray<LightGroupLook, world::LightGroupNames::MAX_COUNT> light_groups;

        /**
         * @brief Dim the lamps of a group, their glowing meshes and their baked light. The scene file lists the names.
         * It costs nothing for the single lamps, so it can change in every frame.
         */
        WG_ENGINE_API void set_light_group(StringId group, const Color& color, f32 brightness) noexcept;

        void set_light_group(StringId group, f32 brightness) noexcept {
            set_light_group(group, {1.0f, 1.0f, 1.0f}, brightness);
        }

        /** @brief Return the last values, or white with full brightness. */
        [[nodiscard]] WG_ENGINE_API LightGroupLook get_light_group(StringId group) const noexcept;
    };

    /**
     * @brief World data with the image settings at the position of the active camera.
     *
     * `blend_post_process` calculates it in every frame. Systems between it and `collect_camera` can change the result.
     */
    struct CameraLook {
        static constexpr StringView NAME = "wmoge.simulation.CameraLook";

        render::PostProcessSettings post_process;
        render::ColorTableBlend     color_table_blend;
    };

    /** @brief World data with the active screen effects. Game code changes it, for example while the player is hurt. */
    struct ScreenEffects {
        static constexpr StringView NAME          = "wmoge.simulation.ScreenEffects";
        static constexpr usize      MAX_EFFECTS   = 16;
        static constexpr usize      MAX_OVERRIDES = 8;

        struct Effect {
            Handle<render::ScreenEffect>                   effect;
            f32                                            strength = 0.0f; ///< Zero costs nothing.
            i8                                             priority = 0;    ///< Higher ones run later.
            FixedArray<render::EffectValue, MAX_OVERRIDES> parameters;
        };

        FixedArray<Effect, MAX_EFFECTS> effects;
    };

    /** @brief Object in the render scene, a companion of MeshRenderer. */
    struct RenderInstance {
        static constexpr StringView NAME = "wmoge.simulation.RenderInstance";

        render::InstanceHandle handle;     ///< Null if nothing is drawn.
        u64                    assets = 0; ///< Hash of the mesh and the materials in use.

        StringId unknown_light_group; ///< Name for which the warning is in the log.

        // Changes that did not fit into the last packet and must be sent again.
        bool has_lost_renderer  = false;
        bool has_lost_transform = false;
    };

    /** @brief Point or spot light in the render scene, a companion of Light. */
    struct RenderLight {
        static constexpr StringView NAME = "wmoge.simulation.RenderLight";

        render::LightHandle handle; ///< Null for directional lights.
        render::LightDesc   desc;   ///< Last values that were sent.

        StringId unknown_light_group; ///< Name for which the warning is in the log.
    };

    /** @brief Decal in the render scene, a companion of Decal. */
    struct RenderDecal {
        static constexpr StringView NAME = "wmoge.simulation.RenderDecal";

        render::DecalHandle       handle; ///< Null without an asset or a visible target.
        render::DecalInstanceDesc desc;   ///< Last values that were sent.

        // With a target
        ecs::Entity target;
        Affine3 placement; ///< Last one of the decal itself. If it changes, the decal gets a new place on the target.
        Affine3 on_target; ///< Place of the decal relative to the target.
    };

    /** @brief Fake light in the render scene, a companion of FakeLight. */
    struct RenderFakeLight {
        static constexpr StringView NAME = "wmoge.simulation.RenderFakeLight";

        render::FakeLightHandle handle;
        render::FakeLightDesc   desc; ///< Last values that were sent.
    };

    /** @brief Flare in the render scene, a companion of Flare. */
    struct RenderFlare {
        static constexpr StringView NAME = "wmoge.simulation.RenderFlare";

        render::FlareHandle handle; ///< Null without an asset.
        render::FlareDesc   desc;   ///< Last values that were sent.
    };

    /** @brief Baked light in the render scene, a companion of ProbeVolume. */
    struct RenderProbeVolume {
        static constexpr StringView NAME = "wmoge.simulation.RenderProbeVolume";

        render::ProbeVolumeHandle handle; ///< Null without baked light.
        render::ProbeVolumeDesc   desc;   ///< Last values that were sent.
    };

    /** @brief Reflection of a room in the render scene, a companion of ReflectionProbe. */
    struct RenderReflectionProbe {
        static constexpr StringView NAME = "wmoge.simulation.RenderReflectionProbe";

        render::ReflectionProbeHandle handle; ///< Null without a cubemap.
        render::ReflectionProbeDesc   desc;   ///< Last values that were sent.
    };

    /** @brief Fog in the render scene, a companion of FogVolume. */
    struct RenderFogVolume {
        static constexpr StringView NAME = "wmoge.simulation.RenderFogVolume";

        render::FogVolumeHandle handle;
        render::FogVolumeDesc   desc; ///< Last values that were sent.
    };

    /**
     * @brief Blend two kinds of weather, for example while it starts to rain. The weight belongs to the second one.
     *
     * Textures and the kind of sky change in the middle. Write the result to `WorldLook`.
     */
    [[nodiscard]] WG_ENGINE_API render::Environment
    mix_environments(const render::Environment& first, const render::Environment& second, f32 weight) noexcept;

} // namespace wmoge::simulation
