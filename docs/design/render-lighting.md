# Render lighting

[Render](render.md) · [Deferred](render-deferred.md) · [Atmosphere](render-atmosphere.md) · [GI](render-gi.md) · [Materials](render-materials.md) · [Post-processing](render-post.md) · [RDG](rdg.md)

**Status** — Approved design. Implemented except for static objects of worlds, dimming by light group and reflections of the sky. See [decisions](#decisions).

This document covers units, the G-buffer, decals, direct lights, shadows and reflections. The main target is a [detailed, enclosed environment](../../README.md#project-goals) with many small lights.

## Units

**Rendering is physically based.** Materials, lights, camera and air use real units, and every field names its unit in the schema or header.

| Value | Unit |
| --- | --- |
| Directional light | Lux |
| Point, spot and fake lights | Lumens |
| Emission, sky, ambient light | Nits (cd/m²) |
| Exposure | EV100 |
| Distance, angle, time | Meters, radians, seconds |
| Density of fog and clouds | 1/m |
| Color | Linear, with sRGB primaries |

- A point light spreads its lumens evenly over the sphere. A spot light converts them with 1/π regardless of its cone, so changing the angle does not change the brightness.
- **HDR textures already contain the exposure of the previous frame.** Direct sunlight would otherwise exceed their range. Effects that read older images scale them by the change.

## G-buffer

| Texture | Format | Contents | Decals |
| --- | --- | --- | --- |
| Color | RGBA8, sRGB | Base color, occlusion | Blend the color |
| Normal | RGB10A2 | Normal as x, y, z | Blend |
| Surface | RGBA8 | Roughness, metallic, specular, custom 1 | Blend roughness and metallic |
| Motion | RG16F | Motion since the last frame | — |
| Light | R11G11B10F | Emission, then [fake lights](#fake-lights) | Add emission |
| Object | R32, integer | Instance (17 bits), shading model (4), flags (3), custom 2 (8) | Read |
| Depth | D32F | [Reversed depth](math.md#conventions) | Read |

- This takes 28 bytes per pixel, about 58 MB at 1080p.
- **All opaque surfaces are deferred, whatever their shading model.** Only transparent objects are lit in their pixel shader, with the same functions and light data.
- Flags are `ReceiveDecals` and `Sparkles`. One is free.
- 17 bits limit a scene to 131,072 instances. Particles write no instance.
- The object texture also answers [picking](render.md#scene-and-frame-packet) of opaque objects in the editor.

| Shading model | Custom 1 | Custom 2 |
| --- | --- | --- |
| `Lit`, `Unlit` | — | — |
| `Skin` | Thickness | Skin profile |
| `Cloth` | Strength of the fuzz | — |
| `Foliage` | Light passing through | — |
| `ClearCoat` | Strength of the coat | Roughness of the coat |
| `Hair` | Direction of the strands | Shift of the highlight |

## Decals

A decal changes the surface below it, such as blood, dirt, wet spots or bullet holes.

```text
asset Decal {
    color:    ref<Texture>;                    // With opacity
    normal:   ref<Texture>;
    mask:     ref<Texture>;                    // Roughness, metallic
    tint:     optional<Color>;                 // White if absent
    emission: f32 = 0 [unit("nt"), min(0)];
}
```

```cpp
struct DecalInstanceDesc {
    Handle<Decal>  decal;
    Affine3        transform;                  // Cube with an edge length of one that projects the decal. Relative to the target if there is one
    f32            opacity;
    f32            fade_angle;                 // Radians. Fades on steep surfaces
    i8             priority;
    InstanceHandle target;                     // Optional: affects only this instance
};
```

`decals_vs_ps` draws all visible boxes over the finished G-buffer in **one instanced draw**, ordered by priority. Each pixel finds its place in the box from depth and blends the result. Fixed blending is enough, because the normal is stored without packing.

- The z axis of the box points away from the surface, and its y axis to the top of the image.
- The angle comes from the depth of neighboring pixels, so normal maps do not change it.
- **One engine shader with fixed features.** Decals have no graphs in the first version.
- They affect only surfaces with `ReceiveDecals`, which is on for static objects. Otherwise a stain on the floor would slide over a character.
- `target` suits a bullet hole in a door. The decal keeps its place on the target and follows it without any work of the game.
- The game decides how long a decal lives and fades it with `opacity`.
- Decals do not appear on transparent objects or in `RendererPreview`.
- Wounds on skinned characters need another method. Use the `custom` value of the instance first.

## View cells

Divide the view into 32 × 18 × 32 cells, thinner near the camera. This is clustered deferred lighting: like tiles, but also split by depth.

1. The CPU finds the lights and volumes in view and keeps the most important ones.
2. `view_cells_cs` tests them against each cell.
3. Each cell stores **one bit per object**.

| Object | Visible at once |
| --- | --- |
| Lights | 256 |
| Probe volumes, fog volumes, reflection probes | 64 each |

This takes 56 bytes per cell, about 1 MB at any resolution. **All shaders use these cells**, so no effect needs its own search. Bits cannot overflow in one crowded cell and keep the order of priority.

## Lights

```cpp
struct LightDesc {
    LightType       type;                      // Directional, Point, Spot
    Vec3            position, direction;
    Vec3            up;                        // Toward the top of the pattern
    Color           color;
    f32             intensity;                 // Lux for directional lights, otherwise lumens
    f32             range;                     // Meters
    f32             inner_angle, outer_angle;  // Radians
    f32             source_radius;             // Meters. Larger highlights
    Handle<Texture> pattern;                   // Optional, spot lights only
    LightBake       bake;                      // None, Indirect, Full
    u8              light_group;               // Also dims the light itself. Zero is never dimmed
    f32             fog_intensity;             // Strength in fog
    LightFlags      flags;                     // CastShadow, FastInFog
};
```

- A scene has **one directional light** at a time, the sun or the moon.
- `pattern` shapes the beam. A flashlight needs it to look real.
- Direct light is always calculated in real time, except for `Full` lights, which exist only in the [probes](render-gi.md#light-groups).

`lighting_cs` calculates each pixel in this order:

1. Read the G-buffer.
2. Add the directional light and the lights of the cell, with shadows.
3. Add [probe light](render-gi.md), darkened by [ambient occlusion](render-post.md#ambient-occlusion).
4. Add the light texture and write a new HDR texture.

Surfaces use the GGX model with diffuse Lambert light. The other shading models add their part.

### Fake lights

A fake light imitates a point or spot light where a real one is not worth its cost.

```cpp
struct FakeLightDesc {
    LightType       type;                      // Point, Spot
    Vec3            position, direction, up;
    Color           color;
    f32             intensity;                 // Lumens
    f32             range, outer_angle;        // Meters, radians
    Handle<Texture> pattern;                   // Optional
};
```

`fake_lights_vs_ps` draws one quad per light after the decals. It reads color, normal and depth and adds diffuse light to the light texture.

- **No highlights, no shadows, no effect on fog or transparent objects.**
- They use no view cells, so they do not count as visible lights.
- They shine through walls. Place them with care.

## Shadows

| Light | Shadow | Tiles |
| --- | --- | --- |
| Directional | Always, if enabled | 4 cascades |
| Spot | Selected lights | 1 |
| Point | Few lights | 6 |

Most lights cast no shadow. **Cascades have their own texture** with four parts of 2048 × 2048, about 64 MB, and take no space from the atlases. **Two atlases of 4096 × 4096 with the same layout** serve spot and point lights. They belong to the scene, are created with its first shadow, are [imported](rdg.md#resources-across-frames) into the graph and take about 128 MB.

| Atlas | Contents |
| --- | --- |
| Static | Only instances with the flag `Static`, which [static objects](world.md#static-objects) of a world have |
| Final | A copy of the static tile plus moving objects. Shaders read this one |

| What happened | Work |
| --- | --- |
| Nothing in range changed | None |
| An object in range moved | Copy the tile, draw moving objects |
| The light is new, or a static object changed | Draw both parts |
| The light itself moves | Draw everything into the final atlas |

- **Three passes serve all tiles:** draw static, copy, draw moving. [Culling](render-geometry.md#culling) handles the tiles together with the camera.
- **Tiles** have 128 to 2048 pixels per side, chosen from the size of the light on screen. The size changes only after a clear difference, because each change draws the tile again. A light takes at most a quarter of the atlas.
- **A full atlas first makes all tiles smaller.** Only if the smallest size does not help, the least important lights lose their shadows and shine without them. Lights outside the view give up their tiles first.
- **Budget.** `max_shadow_tiles_per_frame` limits updates. Moving lights come first, then lights without a tile, then the largest on screen.
- A new light stays dark until its first tile is ready. It would shine through walls otherwise.
- **Cascades.** The two near ones are drawn every frame, the far ones alternate. They are not cached, because they move with the camera.
- Filter with a few rotated samples, which TAA smooths. Contact shadows and shadows that soften with distance follow later.
- The CPU does not know that a light is hidden behind a wall, so lights of the next room use tiles too. A test on the GPU can follow.

## Reflections

| Source | Use |
| --- | --- |
| Screen-space reflections (SSR) | Detail where the reflected object is visible |
| Reflection probe, a cubemap per room | Everything else in rooms |
| [Reflected sky](render-atmosphere.md#light-of-the-sky) | Outdoors, where no reflection probe applies |

```cpp
struct ReflectionProbeDesc {
    Handle<Texture> cubemap;
    Affine3         transform;                 // Box of the room
    f32             blend_distance;            // Meters
    i8              priority;
};
```

| Step of `reflections_cs` | Work |
| --- | --- |
| Trace | Half resolution, rays through the depth pyramid, only for surfaces up to `max_roughness` |
| Filter | Use neighbors and the previous frame |
| Combine | SSR where it found something, otherwise the cubemap |

- Without SSR, only the last step runs, the shader `reflections_combine_cs`. Low `reflection_quality` or `screen_space = false` switch SSR off.
- Without TAA, the filter uses no previous frame and the noise stands still.
- Cubemaps are corrected by the box of the room, so reflections sit in the right place.
- The component `ReflectionProbe` of a static node gives position and box. [Baking](render-gi.md#baking) fills in the cubemap.
- They are stored relative to their own light and multiplied by the current [probe light](render-gi.md). When the light goes out, the reflection becomes dark too.
- Up to `max_reflection_probes` loaded cubemaps of 256 × 256 share one array. 64 take about 34 MB.
- Without a cubemap, surfaces mirror the probe light. Outside all probe volumes, they mirror the sky.
- Transparent objects use only the cubemap.
- **There are no real mirrors.** They need a second view of the scene.

## Later

Refraction and water, area lights, contact shadows.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Deferred lighting in `RendererDeferred` | Many lights and screen effects need surface data. Transparent objects need a forward path | Forward with light lists saves memory but needs extra passes for normals and motion |
| Clustered instead of tiled lights | Fog, particles and transparent objects share the lists, and depth differences do not add lights | Flat tiles are simpler but useless for anything in the air |
| Bits instead of lists per cell | Fixed memory, no overflow, stable order. Limits the visible objects | Lists allow more objects but can overflow in crowded cells |
| Shading model in the G-buffer | Every opaque surface uses the same path | Forward passes for special surfaces repeat lighting and miss screen effects |
| Decals over the G-buffer | Geometry shaders stay fast, and the cost follows the covered pixels. Not on transparent objects | Evaluating decals in the geometry shader works everywhere but slows down every pixel |
| Normal without packing | Hardware can blend it. Slightly less precise on smooth surfaces | Two packed channels are more precise but cannot be blended |
| Object texture | Needed by decals and shading models, also gives picking. Costs 4 bytes per pixel | Stencil is smaller but cannot change per instance |
| Cached shadow atlases | Many lights with shadows in mostly static rooms. Needs care when objects move | Drawing all shadows every frame is simple but limits the number of lights |
| Physical units | Values from real lamps and cameras work together | Free numbers need new tuning for every room and exposure |
