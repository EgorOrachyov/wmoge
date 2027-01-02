# Render atmosphere

[Render](render.md) · [Deferred](render-deferred.md) · [Lighting](render-lighting.md) · [GI](render-gi.md) · [VFX](render-vfx.md)

**Status** — Approved design. Sky, clouds and fog are implemented. The light of the sky still comes evenly from all directions and has no reflection. Wind moves only clouds so far. See [decisions](#decisions).

This document covers sky, clouds, fog and wind.

## Environment

Everything that belongs to the weather is one struct per scene. Simulation blends it and sends it with the [frame packet](render.md#scene-and-frame-packet).

```cpp
struct Environment {
    Color         ambient_color;
    f32           ambient_intensity;           // Nits. `Color` and `Atmosphere` skies replace it
    SkySettings   sky;
    CloudSettings clouds;
    HeightFog     height_fog;
    WindSettings  wind;
};
```

`simulation::mix_environments` blends two of them. Textures and the kind of sky change in the middle.

## Sky

```text
enum SkyMode : u8 { None, Color, Texture, Atmosphere }

struct SkySettings {
    SkyMode         mode;
    Color           color;                     // Of the sky, or multiplies the texture
    f32             intensity;                 // Nits
    Handle<Texture> texture;                   // Panorama with -Z in the center

    f32             air_density, haze_density, ozone_density;   // Compared with the earth
    Color           ground_color;              // Part of the light that the ground returns
    f32             sun_size;                  // Radians, also of the moon
    Handle<Texture> sun_texture;               // Optional, for the moon
    Handle<Texture> stars;                     // Optional panorama
    f32             star_intensity;            // Nits
    Quat            star_rotation;             // From the world to the texture
};
```

| Mode | Sky | Ambient light |
| --- | --- | --- |
| `None` | Black, without clouds | `ambient_color` from all directions |
| `Color` | One color | The same color from above |
| `Texture` | Panorama | `ambient_color` from above, which must match the image |
| `Atmosphere` | Calculated | Average of the calculated sky above and of the ground below |

`Atmosphere` computes a physical sky with scattering from small tables, about 0.6 MB in total. Parameters are air density, haze and ozone.

| Table | Size | Updated |
| --- | --- | --- |
| Light through the air | 256 × 64 | When the air changes |
| Multiple scattering | 32 × 32 | When the air changes |
| Sky around the camera | 192 × 108 | Every frame |
| Haze over distance | 32 × 32 × 32 | Every frame |

- **The intensity of the directional light is given above the atmosphere.** The renderer calculates what reaches the ground, so a sunset turns red by itself. Other sky modes use the value unchanged.
- Haze reaches 50 km and has no shadows.
- At night, simulation makes the moon the directional light. Textures supply stars and the moon.
- Indoors, the sky is one more [light group](render-gi.md#light-groups) in the probes, so light through a window follows the time of day.

### Light of the sky

The sky lights everything outside of [probe volumes](render-gi.md#probe-volumes).

- **Ambient light has two colors, from above and from below.** Surfaces between both directions get a mixture, calculated like the light of a probe. The underside of a car is therefore darker than its roof.
- From below comes the light that the ground returns. `Color` and `Texture` skies multiply the light from above by `ground_color`. `Atmosphere` also includes the sun on the ground.
- The CPU calculates both colors together with the light of the sun at the ground, because values from the GPU would arrive some frames late. It works like the shader with fewer samples and runs again only when the sun or the air has changed.
- **Smooth surfaces reflect the sky** from a cubemap of about 64 pixels per side with one mip for each roughness. It contains the sky, the clouds and the ground color, but not the sun, which already makes its own highlight. It is drawn again over several frames when the sky or the clouds change.
- The reflection applies where no [reflection probe](render-lighting.md#reflections) does, fades with the ambient light at the border of a probe volume and is darkened by ambient occlusion. **A room without probes reflects the sky**, just as it gets its ambient light.

## Clouds

```cpp
struct CloudSettings {
    f32             coverage;                  // 0 to 1
    f32             density;                   // 1/m
    f32             base_height, thickness;    // Meters
    Handle<Texture> weather_map;               // Optional: red is the coverage, green makes clouds tall
    f32             weather_size;              // Meters after which the map repeats
};
```

1. **Shape.** Two tiling 3D noise textures, generated when the first clouds appear, and the weather map. Without a map, noise replaces it.
2. **March.** Follow each ray through the layer, with a few extra steps toward the sun. An approximation of multiple scattering gives bright edges and dark bases.
3. **History.** Images have half the resolution. Each frame calculates a quarter of their pixels, and the rest comes from earlier frames.
4. **Shadow.** A texture with 256 × 256 pixels for 16 km, seen from the sun, darkens the ground and the fog. It repeats farther away.

- **Sky and clouds run only for screen tiles that show sky**, 16 × 16 pixels each. In a closed room they cost almost nothing.
- Clouds also dim the ambient light and make it gray.
- `cloud_quality` selects 24, 40 or 64 steps per ray.
- There is one layer, seen from below. The camera cannot fly through it.

## Fog

A 3D grid in front of the camera, also called froxels, collects fog and light. It has 160 × 90 × 64 cells at high quality, covers 64 m and takes about 37 MB. Cells near the camera are thinner. Beyond the grid, height fog and the haze of the sky continue from a formula, with light of the sun and the surroundings but without lamps and shadows. Clear air costs nothing.

| Step | Work |
| --- | --- |
| Density, `fog_density_cs` | Write height fog and all fog volumes. The [view cells](render-lighting.md#view-cells) name the volumes |
| Light, `fog_light_cs` | Add the lights of the cell with one shadow sample, probe light and emission. Light scatters mostly forward or evenly, as `anisotropy` says |
| History, `fog_light_cs` | Blend with the previous frame to hide noise. Works without TAA too |
| Sum, `fog_sum_cs` | Add fast lights, then sum up light and density from front to back |

`fog_apply_cs` applies the sum to opaque pixels, together with the haze. Transparent objects and particles read the grid themselves.

```cpp
struct HeightFog {
    f32   density;                             // 1/m at the base height and below
    f32   base_height, falloff;                // Meters
    Color albedo;
    f32   anisotropy;                          // Forward scattering
    f32   max_distance;                        // Meters
};

struct FogVolumeDesc {
    FogShape shape;                            // Box, Sphere
    FogBlend blend;                            // Add, or Remove for clear rooms
    Affine3  transform;                        // Of a cube with an edge length of one
    f32      density;                          // 1/m
    f32      edge_falloff;                     // Meters
    Color    albedo;
    Color    emission;                         // Nits per meter
    f32      anisotropy;
    f32      noise_scale, noise_amount;
    Vec3     noise_velocity;                   // m/s
};
```

- **Smaller volumes apply after larger ones.** So `Remove` clears a room, and a small volume can still put steam into it. At most 64 volumes are visible at once, the largest ones first.
- **Fast lights such as a flashlight** would leave a trail in the history. Lights with `FastInFog` are added after it, with more samples.
- Lights without shadows shine through walls, which is clearly visible in fog. Reduce their `fog_intensity`.
- The component `FogVolume` places volumes in a scene. `WorldLook` contains the height fog.
- Additive objects get dimmer in fog, but never add fog themselves.
- Flares and sparkles get dimmer too.
- Fine or very thin fog looks soft, because the grid is coarse.

## Wind

```cpp
struct WindSettings {
    Vec3 direction;
    f32  speed;                                // m/s
    f32  gust_strength, gust_scale;            // 0 to 1, meters
};
```

| Movement of plants | Strength comes from |
| --- | --- |
| Trunk sways | Height above the ground |
| Branches bend | Wind weights in the vertices |
| Leaves flutter | Wind weights and a random phase |

- The function is part of the [shared deformation code](render-geometry.md#deformation). It runs for the current and the previous time, because TAA needs correct motion.
- Particles and clouds use the same settings.
- **Interaction.** Up to 16 spheres in the packet push plants aside, for example around characters.
- Plants inside buildings set the instance flag `NoWind`.
- Shadows ignore wind at first. Otherwise every plant would redraw its [shadow tiles](render-lighting.md#shadows) in each frame.

## Later

Fog written by particles, ray-marched fog beyond the grid, several cloud layers.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| One struct for the environment | Weather is blended, stored and edited as a whole | Separate objects can contradict each other, such as clouds without wind |
| Sun above the atmosphere | Color and strength at the ground follow the time of day | Values at the ground need an artist for every hour |
| Two ambient colors | Objects outdoors have a lit and a shaded side without baking. Hardly more expensive than one | One color looks flat. Full spherical harmonics add little for a sky |
| Cubemap of the sky | Wet streets and windows follow the time of day | Baked reflection probes show one fixed sky. Reading the sky directly is always sharp |
| Clouds from 2D data and noise | Small memory and free changes of weather | Stored 3D clouds allow flying through but need much memory |
| Fog grid | Correct beams and shadows, shared by opaque and transparent objects. Coarse detail | Fog planes and cards are cheap but do not react to light |
| Grid near, rays and formulas far | Detail where lights and shadows matter | One method for all distances is too coarse near or too slow far |

## References

- [A Scalable and Production Ready Sky and Atmosphere Rendering Technique](https://sebh.github.io/publications/egsr2020.pdf)
- [Creating the Atmospheric World of Red Dead Redemption 2 — SIGGRAPH 2019](https://advances.realtimerendering.com/s2019/index.htm)
- [The Real-time Volumetric Cloudscapes of Horizon Zero Dawn — SIGGRAPH 2015](https://www.advances.realtimerendering.com/s2015/The%20Real-time%20Volumetric%20Cloudscapes%20of%20Horizon%20-%20Zero%20Dawn%20-%20ARTR.pdf)
- [Volumetric fog of The Last of Us Part II](https://www.youtube.com/watch?v=lo5VN2nOL98)
