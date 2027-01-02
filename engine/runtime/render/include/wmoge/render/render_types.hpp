// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/flags.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/color.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/rhi/format.hpp>

namespace wmoge::render {

    class Decal;
    class LensFlare;
    class LightProbes;
    class ScreenEffect;
    class Material;
    class MaterialInstance;
    class Mesh;
    class Renderer;
    class RenderScene;
    class Texture;

    struct DecalInstance;
    struct FakeLight;
    struct Flare;
    struct Instance;
    struct Light;
    struct ProbeVolume;
    struct ReflectionProbe;
    struct FogVolume;

    // Objects of one scene.
    using DecalHandle           = Handle<DecalInstance>;
    using FakeLightHandle       = Handle<FakeLight>;
    using FlareHandle           = Handle<Flare>;
    using InstanceHandle        = Handle<Instance>; ///< Mesh instance.
    using LightHandle           = Handle<Light>;    ///< Point or spot light.
    using ProbeVolumeHandle     = Handle<ProbeVolume>;
    using ReflectionProbeHandle = Handle<ReflectionProbe>;
    using FogVolumeHandle       = Handle<FogVolume>;
    using RendererHandle        = Handle<Renderer>;
    using SceneHandle           = Handle<RenderScene>;

    /** @brief How the vertices of an instance move. Materials never move vertices. */
    enum class Deformation : u8 {
        Static,
        Skinned, ///< Not implemented yet.
        Cloth,   ///< Not implemented yet.
        Foliage, ///< Not implemented yet.
    };

    enum class InstanceFlag : u8 {
        Visible       = 1 << 0,
        CastShadow    = 1 << 1,
        Static        = 1 << 2, ///< Never moves, so light can be baked and shadows can be kept.
        ReceiveDecals = 1 << 3,
        NoWind        = 1 << 4,
    };

    using InstanceFlags = Flags<InstanceFlag>;

    [[nodiscard]] constexpr InstanceFlags operator|(InstanceFlag lhs, InstanceFlag rhs) noexcept {
        return InstanceFlags(lhs) | rhs;
    }

    /** @brief Uses of a material. Each renderer needs some of them. */
    enum class MaterialPass : u8 {
        Depth       = 1 << 0,
        Shadow      = 1 << 1,
        Picking     = 1 << 2,
        GBuffer     = 1 << 3,
        Forward     = 1 << 4,
        Transparent = 1 << 5,
    };

    using MaterialPasses = Flags<MaterialPass>;

    [[nodiscard]] constexpr MaterialPasses operator|(MaterialPass lhs, MaterialPass rhs) noexcept {
        return MaterialPasses(lhs) | rhs;
    }

    enum class ViewType : u8 {
        Main,
        Thumbnail,
        MaterialPreview,
    };

    /** @brief Placement and lens of a view. It looks along its negative Z axis. */
    struct Camera {
        Affine3 world_from_camera;
        f32     vertical_fov  = 1.0f;  ///< Radians.
        f32     near_distance = 0.05f; ///< Meters. There is no far plane.
    };

    struct FrameTime {
        f64 seconds = 0.0;  ///< Since the start of the world.
        f32 delta   = 0.0f; ///< Seconds since the last frame.
    };

    /** @brief Another color table that is mixed with the one of the image settings. */
    struct ColorTableBlend {
        Handle<Texture> table;
        f32             weight = 0.0f; ///< One shows only this table. Null and zero leave the other one unchanged.
    };

    /** @brief New value of a parameter of an effect. Unneeded numbers are ignored. */
    struct EffectValue {
        StringId name;
        Vec4     value;
    };

    /** @brief Screen effect that changes the image of one frame. */
    struct ActiveScreenEffect {
        Handle<ScreenEffect>    effect;
        Span<const EffectValue> parameters;      ///< Replace the values of the asset.
        f32                     strength = 1.0f; ///< Mixes the effect with the image. Zero costs nothing.
        i8                      priority = 0;    ///< Higher ones run later.
    };

    /** @brief The sun or moon. */
    struct DirectionalLight {
        Vec3  direction    = {0.0f, -1.0f, 0.0f}; ///< Unit vector in which the light travels.
        Color color        = {1.0f, 1.0f, 1.0f};
        f32   intensity    = 0.0f; ///< Lux on a surface that faces the light.
        bool  casts_shadow = true;
    };

    enum class LightType : u8 {
        Point,
        Spot,
    };

    enum class LightFlag : u8 {
        CastShadow = 1 << 0,
        FastInFog  = 1 << 1, ///< Leaves no trail in fog while it moves. Costs more, so use it for flashlights.
    };

    using LightFlags = Flags<LightFlag>;

    /** @brief Light with a place in the scene. */
    struct LightDesc {
        LightType       type = LightType::Point;
        Vec3            position;
        Vec3            direction     = {0.0f, 0.0f, -1.0f}; ///< Unit vector in which a spot light shines.
        Vec3            up            = {0.0f, 1.0f, 0.0f};  ///< Toward the top of the pattern.
        Color           color         = {1.0f, 1.0f, 1.0f};
        f32             intensity     = 0.0f;  ///< Lumens.
        f32             range         = 10.0f; ///< Meters. Nothing beyond it is lit.
        f32             inner_angle   = 0.4f;  ///< Radians between the axis and the border of the full strength.
        f32             outer_angle   = 0.6f;  ///< Radians between the axis and the end of the light.
        f32             source_radius = 0.0f;  ///< Meters. Larger sources have larger highlights.
        Handle<Texture> pattern;               ///< Optional shape of the beam, spot lights only.
        f32             fog_intensity = 1.0f;  ///< Multiplies the light that fog scatters. Zero costs nothing.
        u8              light_group   = 0;     ///< Entry of `LightGroups` that multiplies the light.
        LightFlags      flags;

        friend bool operator==(const LightDesc&, const LightDesc&) noexcept = default;
    };

    /**
     * @brief Box that projects a decal onto the surfaces inside.
     *
     * The transform maps a cube with an edge length of one. Its z axis points away from the surface, its y axis to the
     * top of the image.
     */
    struct DecalInstanceDesc {
        Handle<Decal>  decal;
        Affine3        transform; ///< Relative to the target if there is one, so the decal follows it.
        f32            opacity    = 1.0f;
        f32            fade_angle = 1.2f; ///< Radians between z axis and surface at which the decal disappears.
        i8             priority   = 0;    ///< Higher ones cover others.
        InstanceHandle target;            ///< Optional object that is the only one affected.

        friend bool operator==(const DecalInstanceDesc&, const DecalInstanceDesc&) noexcept = default;
    };

    /**
     * @brief Light without highlights and shadows. It costs little, but shines through walls.
     * Transparent objects and fog ignore it.
     */
    struct FakeLightDesc {
        LightType       type = LightType::Point;
        Vec3            position;
        Vec3            direction   = {0.0f, 0.0f, -1.0f}; ///< Unit vector in which a spot light shines.
        Vec3            up          = {0.0f, 1.0f, 0.0f};  ///< Toward the top of the pattern.
        Color           color       = {1.0f, 1.0f, 1.0f};
        f32             intensity   = 0.0f; ///< Lumens.
        f32             range       = 3.0f; ///< Meters. Nothing beyond it is lit.
        f32             outer_angle = 0.6f; ///< Radians between the axis and the end of the light.
        Handle<Texture> pattern;            ///< Optional shape of the beam, spot lights only.

        friend bool operator==(const FakeLightDesc&, const FakeLightDesc&) noexcept = default;
    };

    /** @brief Bright point that causes reflections in the lens. */
    struct FlareDesc {
        Handle<LensFlare> flare;
        Vec3              position;
        Vec3              direction  = {0.0f, 0.0f, -1.0f}; ///< Unit vector in which it shines.
        Color             color      = {1.0f, 1.0f, 1.0f};
        f32               intensity  = 1.0f;  ///< Multiplies the elements. Does not depend on the exposure.
        f32               cone_angle = 3.15f; ///< Radians from the direction. Viewers outside see no flare.

        friend bool operator==(const FlareDesc&, const FlareDesc&) noexcept = default;
    };

    /** @brief Box with baked light, usually one for each room. Without any, the light of the environment applies. */
    struct ProbeVolumeDesc {
        Handle<LightProbes> probes;
        Affine3             transform; ///< Maps a cube with an edge length of one around the origin to the box.
        i32                 priority       = 0;    ///< Higher ones cover others.
        f32                 blend_distance = 0.5f; ///< Meters. Width of the soft border inside the box.

        friend bool operator==(const ProbeVolumeDesc&, const ProbeVolumeDesc&) noexcept = default;
    };

    /** @brief Box of a room with a cubemap that was made in its center. */
    struct ReflectionProbeDesc {
        Handle<Texture> cubemap;               ///< Baked relative to the light in the center.
        Affine3         transform;             ///< Maps a cube with an edge length of one around the origin to the box.
        f32             blend_distance = 0.5f; ///< Meters. Width of the soft border inside the box.
        i8              priority       = 0;    ///< Higher ones cover others.

        friend bool operator==(const ReflectionProbeDesc&, const ReflectionProbeDesc&) noexcept = default;
    };

    /**
     * @brief Factors for the lamps, glowing meshes and baked light of each group. Black switches a group off.
     *
     * The first group holds everything without a group. Keep it white.
     */
    struct LightGroups {
        static constexpr u32 COUNT      = 8; ///< With the sky, which is the last one and follows the environment.
        static constexpr u32 LAMP_COUNT = COUNT - 1;

        Color colors[LAMP_COUNT] = {
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
            {1.0f, 1.0f, 1.0f},
        };
    };

    /** @brief Fog that becomes thinner with the height. */
    struct HeightFog {
        f32   density      = 0.0f;  ///< Part of the light that is lost per meter, at the base and below it.
        f32   base_height  = 0.0f;  ///< Meters.
        f32   falloff      = 10.0f; ///< Meters above the base after which 37 % of the density remain.
        Color albedo       = {1.0f, 1.0f, 1.0f}; ///< Color of the scattered light.
        f32   anisotropy   = 0.0f;               ///< From -1 to 1. Zero scatters evenly, higher values mostly forward.
        f32   max_distance = 1000.0f;            ///< Meters. Behind it, nothing is added.
    };

    enum class FogShape : u8 {
        Box,
        Sphere, ///< Fills the box of the transform, so it can also be an ellipsoid.
    };

    enum class FogBlend : u8 {
        Add,
        Remove, ///< Clears height fog and all larger volumes, for example in rooms.
    };

    /** @brief Part of the air with its own fog. Smaller volumes apply after larger ones. */
    struct FogVolumeDesc {
        FogShape shape = FogShape::Box;
        FogBlend blend = FogBlend::Add;
        Affine3  transform;           ///< Maps a cube with an edge length of one.
        f32      density      = 0.0f; ///< Part of the light that is lost per meter.
        f32      edge_falloff = 0.5f; ///< Width of the soft border inside in meters.
        Color    albedo       = {1.0f, 1.0f, 1.0f};
        Color    emission     = {0.0f, 0.0f, 0.0f}; ///< Nits per meter.
        f32      anisotropy   = 0.0f;
        f32      noise_scale  = 1.0f; ///< Meters.
        f32      noise_amount = 0.0f; ///< From zero for even fog to one.
        Vec3     noise_velocity;      ///< Meters per second.

        friend bool operator==(const FogVolumeDesc&, const FogVolumeDesc&) noexcept = default;
    };

    /** @brief What lies behind all objects. The numbers are also in `sky_cs.hlsl`. */
    enum class SkyMode : u8 {
        None,       ///< The ambient color, without clouds.
        Color,      ///< One color, which is also the ambient light.
        Texture,    ///< Image of all directions. The ambient color must match it.
        Atmosphere, ///< Scattering in the air. Calculates the ambient light and the color of the sun at the ground.
    };

    struct SkySettings {
        SkyMode         mode      = SkyMode::None;
        Color           color     = {1.0f, 1.0f, 1.0f}; ///< Multiplies the texture.
        f32             intensity = 1000.0f;            ///< Nits of a white texel, or of the color.
        Handle<Texture> texture;                        ///< Panorama. The center is the direction -Z.

        /// Part of the light from above that returns from below. An atmosphere also shows it behind all objects.
        Color ground_color = {0.3f, 0.3f, 0.3f};

        // Atmosphere only
        f32             air_density   = 1.0f; ///< Compared with the earth.
        f32             haze_density  = 1.0f;
        f32             ozone_density = 1.0f;
        f32             sun_size      = 0.0093f; ///< Radians across the visible sun or moon.
        Handle<Texture> sun_texture;             ///< For the moon. Without one, it is a bright disk.
        Handle<Texture> stars;                   ///< Panorama.
        f32             star_intensity = 0.02f;  ///< Nits of a white texel.
        Quat            star_rotation;           ///< From the world to the texture.

        friend bool operator==(const SkySettings&, const SkySettings&) noexcept = default;
    };

    /** @brief One layer of clouds above the camera. They need a sky. */
    struct CloudSettings {
        f32             coverage    = 0.0f;      ///< From zero for a clear sky to one for a closed layer.
        f32             density     = 0.04f;     ///< Part of the light that is lost per meter.
        f32             base_height = 1500.0f;   ///< Meters.
        f32             thickness   = 1500.0f;   ///< Meters.
        Handle<Texture> weather_map;             ///< Optional. Red multiplies the coverage, green makes clouds tall.
        f32             weather_size = 30000.0f; ///< Meters after which the map repeats.

        friend bool operator==(const CloudSettings&, const CloudSettings&) noexcept = default;
    };

    /** @brief Moves clouds. */
    struct WindSettings {
        Vec3 direction     = {1.0f, 0.0f, 0.0f}; ///< In which it blows.
        f32  speed         = 0.0f;               ///< Meters per second.
        f32  gust_strength = 0.0f;               ///< From zero to one.
        f32  gust_scale    = 20.0f;              ///< Meters between gusts.

        friend bool operator==(const WindSettings&, const WindSettings&) noexcept = default;
    };

    /** @brief Light, air and weather of the whole world. */
    struct Environment {
        Color         ambient_color     = {1.0f, 1.0f, 1.0f};
        f32           ambient_intensity = 0.0f; ///< Nits from every direction. Some skies replace it.
        SkySettings   sky;
        CloudSettings clouds;
        HeightFog     height_fog;
        WindSettings  wind;
    };

    /** @brief Object made of a mesh and one material instance for each of its slots. */
    struct MeshInstanceDesc {
        Handle<Mesh>                         mesh;
        Span<const Handle<MaterialInstance>> materials; ///< One per material slot. Copied.
        Affine3                              transform;
        Deformation                          deformation   = Deformation::Static;
        Vec4                                 custom        = {}; ///< Free value for materials.
        i8                                   sort_priority = 0;  ///< Transparent objects only. Higher is in front.
        u8                                   light_group = 0; ///< Entry of `LightGroups` that multiplies the emission.
        InstanceFlags flags = InstanceFlag::Visible | InstanceFlag::CastShadow | InstanceFlag::ReceiveDecals;
    };

    /** @brief Size and format of the image that a renderer fills. */
    struct RenderTarget {
        u32         width  = 0; ///< Pixels.
        u32         height = 0;
        rhi::Format format = rhi::Format::Undefined;

        constexpr bool operator==(const RenderTarget&) const noexcept = default;
    };

} // namespace wmoge::render
