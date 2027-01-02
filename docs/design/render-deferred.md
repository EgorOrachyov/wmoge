# Render deferred

[Render](render.md) · [Geometry](render-geometry.md) · [Lighting](render-lighting.md) · [Atmosphere](render-atmosphere.md) · [Post-processing](render-post.md) · [RDG](rdg.md) · [Shaders](shaders.md) · [Debug UI](debug-ui.md)

**Status** — Approved design. Visibility, the G-buffer, view cells, shadows, lighting, probe light, reflections, sky and clouds, fog, transparent objects, [image effects](render-post.md) up to tone mapping, the debug views of these passes and most panels are implemented. See [decisions](#decisions).

This document covers the inside of `render`: folders, the pattern of an effect, all passes and shaders of `RendererDeferred`, and its debug tools.

## Structure

```text
engine/code/runtime/render/
├── include/wmoge/render/   RenderSystem, RenderScene, Renderer, FramePacket, assets, settings
└── src/
    ├── scene/       GPU buffers, handles, packets, uploads, draw groups, lights
    ├── assets/      Geometry memory, textures, material table, loaders
    ├── passes/      One file per effect: culling, shadows, lighting, taa
    ├── debug/       Panels, debug views, own shapes
    └── renderers/   renderer_deferred, renderer_preview, renderer_baking
```

| Object | Exists | Owns |
| --- | --- | --- |
| `RenderSystem` | Once per program | Geometry, textures, materials, engine pipelines |
| `RenderScene` | Once per world | Instances, lights, draw groups, shadow and probe atlases |
| `RendererDeferred` | Once per view | Effects and history |
| `ViewHistory` | In the renderer | Images and values of earlier frames |

## Effects

**An effect is a plain struct that adds its passes with one function.** There is no base class and no registration.

```cpp
struct AmbientOcclusionPass {
    Status initialize(PipelineCache& pipelines);                       // While loading

    rdg::TextureRef add(FrameBuild& frame, const GBuffer& gbuffer);    // Returns the result
};
```

`PipelineCache` belongs to `RenderSystem`. All renderers and effects with the same pass and formats share one pipeline.

`FrameBuild` contains the graph, scene, view and settings. `RendererDeferred::render` connects all effects in one readable function:

```cpp
const VisibilityResult visible = m_visibility.add(frame);              // Occluders, pyramid, culling
const GBuffer gbuffer          = m_gbuffer.add(frame, visible);
m_decals.add(frame, gbuffer);

const ViewCells       cells     = m_view_cells.add(frame);
const ShadowMaps      shadows   = m_shadows.add(frame, visible);
const rdg::TextureRef occlusion = m_occlusion.add(frame, gbuffer);
rdg::TextureRef       color     = m_lighting.add(frame, gbuffer, cells, shadows, occlusion);
```

- The order is visible in one place, and a missing input does not compile.
- **A disabled effect returns a neutral texture**, such as white for ambient occlusion. Other shaders need no variant for it.
- `RendererPreview` uses the same structs without the G-buffer.

## Passes

| Stage | Passes in order |
| --- | --- |
| **Scene** | Update → skinning, cloth → light groups → particles |
| **Visibility** | Occluder depth → depth pyramid → culling |
| **Surfaces** | G-buffer → decals → fake lights → depth pyramid |
| **Light** | View cells → shadows → sky tables and haze → cloud shadow → ambient occlusion → lighting → reflections |
| **Air** | Sky tiles → clouds → sky → fog grid → apply fog and haze → transparent, including [world UI planes](render.md#game-ui) |
| **Image** | TAA or FSR → depth of field → motion blur → flares → exposure → bloom → screen effects → tone mapping → screen effects → copy |
| **Overlay** | [Debug draw](render.md#debug-draw) → [screen UI and projected prompts](render.md#game-ui) → [debug UI](render.md#debug-ui) |

- Stages up to transparent run at render resolution. TAA keeps it, FSR changes it, and all later passes use the [output resolution](render-post.md#order).
- **Lighting writes a new HDR texture**, because a pass cannot read and write the same one in this way.
- Image effects are compute shaders. The window may not allow shader writes, so they write to a normal texture, and `copy_vs_ps` draws the last one to the target. `RendererPreview` does the same.
- The scene stage runs [once per frame](render.md#scene-and-frame-packet), in the first renderer that draws the scene. Sky tables belong to the renderer, because some depend on the camera.

## Shaders

File names end in the [stages they contain](shaders.md#shader-files).

| Area | Files |
| --- | --- |
| Scene | `scene_update_cs`, `skinning_cs`, `light_groups_cs` |
| Visibility | `occluders_cs`, `cull_cs`, `draw_lists_cs`, `depth_pyramid_cs`, `transparent_cull_cs` |
| Geometry | `depth_vs_ps`, `shadow_vs_ps`, `shadow_clear_vs_ps`, `picking_vs_ps` |
| Material templates | `material_gbuffer_vs_ps`, `material_forward_vs_ps`, `material_transparent_vs_ps` |
| Surfaces | `decals_vs_ps`, `fake_lights_vs_ps` |
| Light | `view_cells_cs`, `ambient_occlusion_cs`, `lighting_cs`, `reflections_cs`, `reflections_combine_cs` |
| Air | `sky_tables_cs`, `haze_cs`, `sky_tiles_cs`, `sky_cs`, `cloud_noise_cs`, `clouds_cs`, `cloud_shadow_cs`, `fog_density_cs`, `fog_light_cs`, `fog_sum_cs`, `fog_apply_cs` |
| Image | `taa_cs`, `depth_of_field_cs`, `motion_blur_cs`, `flares_cs`, `flares_vs_ps`, `exposure_cs`, `bloom_cs`, `color_lut_cs`, `tonemap_cs`, `screen_effect_cs`, `copy_vs_ps` |
| Particles | `vfx_spawn_cs`, `vfx_update_cs`, `vfx_arguments_cs`, `vfx_sort_cs` |
| Development | `debug_view_cs`, `debug_texture_cs`, `debug_history_cs`, `debug_histogram_cs`, `debug_geometry_vs_ps`, `debug_draw_vs_ps`, `debug_ui_vs_ps` |

Shared includes hold the logic, so every renderer treats a surface in the same way:

| Include | Contents |
| --- | --- |
| `scene`, `view`, `cells` | GPU structs and access functions |
| `culling` | Tables of meshes and draw groups, tests against a view |
| [`deformation`](render-geometry.md#deformation) | **The only place that calculates vertex positions** |
| `surface`, `gbuffer` | `Surface`, packing and unpacking |
| `brdf`, `lights`, `shadows`, `indirect` | Light calculation |
| `motion`, `taa` | Motion of pixels and use of the previous image |
| `sky`, `sky_tiles`, `clouds`, `phase`, `fog_sample`, `particles`, `color`, `color_lut`, `exposure`, `filter`, `noise` | Helpers |

**Shaders contain no numbers that need tuning.** They receive them as parameters of the pass from [tweakables](#tuning).

## History

`ViewHistory` owns everything a view keeps, [imports it](rdg.md#resources-across-frames) into the graph and swaps it after each frame. A camera cut or a new size drops it.

| Kept | Size at 1080p |
| --- | --- |
| Image for TAA, two copies | 33 MB |
| Reflections, two copies | 8 MB |
| Depth of the previous frame for particle collision. TAA keeps its own in the image | 8 MB |
| Fog light, two copies | 15 MB |
| Clouds, two copies | 10 MB |
| Exposure, visible instances | Below 0.1 MB |

## Debug tools

Everything here is inside `#if WG_ENABLE_NON_RETAIL`. The service `RenderDebugUi` adds the [panels](debug-ui.md#panels).

| Panel | Shows |
| --- | --- |
| `Render/Overview` | GPU time, visible and hidden objects, triangles, draws |
| `Render/Passes` | GPU time per pass, a switch for each effect |
| `Render/Scene` | Instances, lights, decals and probes against their limits |
| `Render/Memory` | Geometry, textures, atlases, history, streaming |
| `Render/Shadows` | Tiles, sizes, updates per frame |
| `Render/Image` | Overrides of [`PostProcessSettings`](render-post.md) |
| `Render/Views` | Debug views and the texture viewer |
| `Render/Tuning` | Tweakables by effect |

- **Counters.** Only the GPU knows what is visible. It writes counters, which the CPU reads two to three frames later. They also report full lists with the name of the setting.
- **Pass times** come from the [timestamps of the RHI](rhi.md#profiling-and-statistics).

### Debug views

| Group | Views |
| --- | --- |
| Surface | Base color, normal, roughness, metallic, occlusion, emission, shading model, motion, depth |
| Light | Direct, probes, reflections, ambient occlusion, shadow cascades, fog |
| Cost | Lights per cell, LOD, mip level, overdraw, wireframe |
| Culling | Occluders, instances, draw groups |
| Image | Rejected TAA history, exposure histogram, focus |

- **Normal shaders contain no debug code.** `debug_view_cs` reads the G-buffer and recalculates one part with the includes of `lighting_cs`. `debug_geometry_vs_ps` draws overdraw and wireframe in a pass of their own, without cutouts. `debug_texture_cs` shows textures.
- **Texture viewer.** Effects offer textures by name, such as `shadow atlas`. The panel selects one with mip, layer and brightness range. The view declares the read, so RDG keeps the texture until the end of the frame.

### Shapes

Shapes of the game arrive [in the packet](debug-draw.md#into-the-frame-packet). `RenderScene` owns a second, small `DebugDraw`, because only the renderer knows what it really used. `render_prepare` fills it, and the same pass draws both.

| Switch | Shows |
| --- | --- |
| Lights | Range and cone. Red if dropped, yellow if waiting for a shadow |
| Volumes | Probes, fog, reflections, decals |
| Probes | Small spheres with their current light |
| Objects | Bounds, LOD, LOD groups |
| Particles | Bounds and number of particles per effect |
| Frozen culling | The view in which culling was frozen |

**Frozen culling** keeps the old view for culling while the camera moves on. Errors then become visible.

### Tuning

| Kind | Examples |
| --- | --- |
| [Tweakable](debug-ui.md#tweakables), constant in Shipping | `TAA_BLEND`, `SHADOW_BIAS`, `OCCLUDER_MIN_SIZE`, `FOG_HISTORY`, `SSR_MAX_ROUGHNESS`, `CLOUD_STEPS` |
| [Setting](render.md#settings) of the player | Quality per effect, render scale, motion blur, film grain |
| [Image settings](render-post.md), per room | Exposure limits, bloom, focus, color table |
| Limits of the game | Visible draws, shadow atlas, probes |

```cpp
WG_TWEAKABLE(f32, TAA_BLEND, 0.08f, 0.01f, 1.0f);

const shaders::taa_cs::Params params{.blend = TAA_BLEND};
```

One file, `quality.cpp`, translates the quality levels into numbers for each effect.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Effects as plain structs, order in one function | Easy to read and debug. A new effect changes the function | A list of registered passes is flexible but hides order and inputs |
| Neutral texture for disabled effects | Few shader variants. Costs one texture read | An option per effect multiplies the variants of the lighting shader |
| One file for vertex positions | Depth and G-buffer always match, and the result is the same in every pass | Copies in each shader drift apart and cause holes |
| Debug views in their own shader | Shipping shaders and their speed stay unchanged | Branches in normal shaders are shorter to write but change what is measured |
| Own shapes of the renderer | Shows dropped lights and real LODs. Costs a second small list | Simulation can only show what was requested |
