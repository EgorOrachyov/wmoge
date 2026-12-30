# Render lighting

[Render](render.md) · [GI](render-gi.md) · [Materials](render-materials.md) · [Post-processing](render-post.md) · [RDG](rdg.md)

**Status** — Approved design. See [decisions](#decisions).

This document covers the G-buffer, direct lights, shadows, reflections, sky, fog and flares. The main target is a [detailed, enclosed environment](../../README.md#project-goals) with many small lights.

## G-buffer

| Texture | Format | Contents |
| --- | --- | --- |
| Color | RGBA8, sRGB | Base color, occlusion |
| Normal | RGB10A2 | Normal in two channels, roughness, 2 spare bits |
| Surface | RGBA8 | Metallic, specular, shading model, custom value |
| Motion | RG16F | Motion since the last frame |
| Light | R11G11B10F | Emission first, then all lighting is added |
| Depth | D32F | [Reversed depth](math.md#conventions) |

This takes 24 bytes per pixel, about 50 MB at 1080p. A compute pass lights the G-buffer. Transparent objects are lit in their pixel shader with the same functions and light data.

## View cells

Divide the view into coarse 3D cells. A compute pass stores for each cell which lights, probe volumes, fog volumes and decals affect it. **All shaders use these lists**, so no effect needs its own search.

## Lights

```cpp
struct LightDesc {
    LightType  type;                           // Directional, Point, Spot
    Vec3       position, direction;
    Color      color;
    f32        intensity, range, inner_angle, outer_angle;
    LightBake  bake;                           // None, Indirect, Full
    u8         light_group;                    // For baked light
    f32        fog_intensity;                  // Strength in fog
    LightFlags flags;                          // CastShadow, FastInFog
};
```

Direct light is always calculated in real time, except for `Full` lights, which exist only in the [probes](render-gi.md#light-groups).

## Shadows

**One shadow atlas serves all lights.** It lives across frames and is [imported](rdg.md#resources-across-frames) into the graph.

| Light | Tiles |
| --- | --- |
| Directional | 4 cascades |
| Spot | 1 |
| Point | 6 |

- **Static objects are drawn once and cached.** Later frames copy this depth and draw only moving objects on top. In enclosed rooms most lights and walls never move, so many lamps can cast shadows.
- A light without moving objects in range needs no update at all.
- The size of a tile follows the size of the light on screen. A limit per frame spreads updates, starting with the most important lights.
- Start with simple filtering. Shadows that soften with distance and short screen-space shadows for contact follow later.
- If the atlas is full, the least important lights lose their shadows.

## Reflections

| Source | Use |
| --- | --- |
| Cubemap per room | Base reflection, baked with the scene |
| Screen-space reflections | Detail where the reflected object is visible |

Cubemaps are stored without their brightness and multiplied by the current [probe light](render-gi.md). When the light goes out, the reflection becomes dark too.

## Sky

```text
enum SkyMode : u8 { None, Color, Texture, Atmosphere }
```

`Atmosphere` computes a physical sky from a few small tables in compute shaders. Parameters are sun direction, air density and haze. It supplies the sky image, haze over distance and ambient light. A moon and star texture cover the night. Clouds come later.

Indoors, the sky is one more [light group](render-gi.md#light-groups) in the probes, so light through a window follows the time of day.

## Fog

A 3D grid in front of the camera collects fog and light. It has 160 × 90 × 64 cells at high quality, covers 64 m by default and takes about 37 MB.

1. **Density.** Write height fog and all fog volumes into the grid.
2. **Light.** Add lights with shadows, probe light and emission.
3. **History.** Blend with the previous frame to hide noise.
4. **Sum.** Add up light and density from front to back.
5. **Apply.** One pass for opaque objects. Transparent objects and particles read the grid.

```cpp
struct FogVolumeDesc {
    FogShape shape;                            // Box, Sphere
    FogBlend blend;                            // Add, or Remove for clear rooms
    Affine3  transform;
    f32      density, edge_falloff;
    Color    albedo, emission;
    f32      anisotropy;                       // Forward scattering
    f32      noise_scale, noise_amount;
    Vec3     noise_velocity;
};
```

- **Fast lights such as a flashlight** would leave a trail in the history. Lights with `FastInFog` are calculated anew in every frame with more samples.
- Lights without shadows shine through walls, which is clearly visible in fog. Reduce their `fog_intensity`.
- Beyond the grid, simple height fog continues.
- Fine or very thin fog looks soft, because the grid is coarse.

## Flares

| Effect | Source |
| --- | --- |
| Lens flare of lamps, car lights or the sun | Object placed in the scene |
| Sparkles in bright places | The image itself |

```text
asset LensFlare {
    elements: array<FlareElement>;             // Texture, size, position, tint
}
```

```cpp
struct FlareDesc {
    Handle<LensFlare> flare;
    Vec3              position, direction;
    Color             color;
    f32               intensity, cone_angle;
};
```

A compute shader tests the visibility of each flare against depth, fades it smoothly and writes quads. Another one finds bright pixels and writes small sprites. **One indirect draw each** shows all of them. A flare is separate from its light, so distant cars can have flares without real lights.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Deferred lighting in `HighDef` | Many lights and screen effects need surface data. Transparent objects need a forward path | Forward with light lists saves memory but needs extra passes for normals and motion |
| Cached shadow atlas | Many lights with shadows in mostly static rooms. Needs care when objects move | Drawing all shadows every frame is simple but limits the number of lights |
| Fog grid | Correct beams and shadows, shared by opaque and transparent objects. Coarse detail | Fog planes and cards are cheap but do not react to light |
| Shared view cells | One pass and one lookup for all local data | Separate lists repeat the work |
| Flares apart from lights | Any object can have one. Simulation keeps both in place | A flare field in the light is convenient but forces a real light |

## References

- [A Scalable and Production Ready Sky and Atmosphere Rendering Technique](https://sebh.github.io/publications/egsr2020.pdf)
- [Volumetric fog of The Last of Us Part II](https://www.youtube.com/watch?v=lo5VN2nOL98)
