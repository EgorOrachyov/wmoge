# Render

[Architecture](../architecture.md#rendering-pipeline) · [Runtime](runtime.md#frame) · [Geometry](render-geometry.md) · [Materials](render-materials.md) · [LOD](render-lod.md) · [Deferred](render-deferred.md) · [Lighting](render-lighting.md) · [Atmosphere](render-atmosphere.md) · [GI](render-gi.md) · [Post-processing](render-post.md) · [VFX](render-vfx.md) · [RDG](rdg.md) · [RHI](rhi.md) · [Shaders](shaders.md)

**Status** — Approved design. See [decisions](#decisions).

This document defines the contract of `render` and how a frame works. The other render documents contain the details. **Rendering is physically based** and uses [real units](render-lighting.md#units) for lights, camera and air.

| Document | Contents |
| --- | --- |
| [render-geometry](render-geometry.md) | Meshes, GPU scene, uploads, culling, instancing, meshlets |
| [render-materials](render-materials.md) | Materials, instances, passes, pipelines, textures |
| [render-lod](render-lod.md) | Streaming of mips and LODs, HLOD, impostors |
| [render-deferred](render-deferred.md) | Structure of the module, all passes and shaders, debug tools |
| [render-lighting](render-lighting.md) | Units, G-buffer, decals, lights, shadows, reflections |
| [render-atmosphere](render-atmosphere.md) | Sky, clouds, fog, wind |
| [render-gi](render-gi.md) | Light probes, light groups, baking |
| [render-post](render-post.md) | Antialiasing, upscaling, ambient occlusion, lens and camera effects, flares, tone mapping, screen effects |
| [render-vfx](render-vfx.md) | Particle effects simulated on the GPU |

## Scope and dependencies

`render` is one L3 runtime module under `engine/code/runtime/render/` and depends on `core`, `di`, `math`, `debug_draw`, `debug_ui`, `jobs`, `asset`, `schema`, `shader`, `rhi` and `rdg`. It uses namespace `wmoge::render`. **It knows nothing about ECS.** Others tell it what changed, so the game, editor, previews and samples use the same renderer.

| Concern | Owner |
| --- | --- |
| Collecting changes from ECS, blending post-process settings | [`simulation`](simulation.md#collecting-for-rendering) |
| Loading and unloading scenes and regions | `world` |
| Poses and final bone matrices | [`animation`](animation.md) |
| Files, loading, memory budget of assets | [`asset`](asset.md) |
| Passes, barriers, temporary resources | [`rdg`](rdg.md) |
| Import and cooking of textures, meshes, materials and effects | Separate development modules `texture_tools`, `mesh_tools`, `material_tools` and `vfx_tools` |
| Light, HLOD and impostor baking | Development plugins |
| Game widgets, placement and text layout | [`ui`](ui.md) and [`text`](text.md) |
| Contents, layout and input of the debug UI | [`debug_ui`](debug-ui.md) |

## Objects

| Object | Role |
| --- | --- |
| `RenderSystem` | Service. Shared geometry, textures, materials and pipelines. Creates scenes and renderers |
| `RenderScene` | Storage for everything placed in a world: instances, skins, lights, decals, fog, reflection probes, flares, effects |
| `Renderer` | Polymorphic. Owns one primary view, its history and all passes |
| `FramePacket` | Changes to one scene, filled by simulation |

| Handle | Identifies |
| --- | --- |
| `Handle<Texture>`, `Handle<Mesh>`, `Handle<MaterialInstance>`, `Handle<VfxEffect>` | Assets, owned by `asset` |
| `SceneHandle`, `RendererHandle` | Objects of `RenderSystem` |
| `InstanceHandle`, `SkinHandle`, `LodGroupHandle`, `LightHandle`, `FakeLightHandle`, `DecalHandle`, `FogHandle`, `ReflectionProbeHandle`, `FlareHandle`, `VfxHandle` | Objects in a scene |

GPU indices of instances, materials and textures stay private to `render`.

## Renderer

```cpp
struct RendererDesc {
    StringId     implementation;               // "preview" or the name of a registered renderer
    ViewType     type;                         // Main, Thumbnail, MaterialPreview
    RenderTarget target;                       // Size and format of the image
};

struct RenderContext {
    rdg::RenderGraph&          graph;
    RenderScene&               scene;
    rdg::TextureRef            target;         // Window or texture of this frame
    Camera                     camera;
    FrameTime                  time;
    const PostProcessSettings& post_process;
    Span<const ActiveScreenEffect> screen_effects;
    bool                       camera_cut;     // Drop history
};

class Renderer {
public:
    virtual ~Renderer() = default;

    virtual Status         render(const RenderContext& context)   = 0;
    virtual Status         set_target(const RenderTarget& target) = 0;
    virtual MaterialPasses get_material_passes() const            = 0;
};
```

| Implementation | Use |
| --- | --- |
| `RendererPreview` | Simple forward rendering for thumbnails, material previews and samples |
| [`RendererDeferred`](render-deferred.md) | The game and the editor's scene view |
| `RendererBaking` | Used by development plugins for light probes, HLOD and impostors |

- **One renderer has one primary view**, set at construction. Shadow maps and other sub-views stay internal. Split screen or a security camera use another renderer.
- `render` adds passes to the shared graph of the frame. It submits nothing itself.
- Scene, meshes, textures and materials on the GPU are shared by all renderers. A renderer only decides which passes run.
- `RendererBaking` is part of `render`, because it uses internal passes. Shipping does not contain it.
- Plugins can register another implementation with `RenderSystem::add_renderer_type`. `RendererDesc` selects it by name. **Effects such as TAA or ambient occlusion are built in and controlled by settings.** Only an [upscaler](render-post.md) such as FSR comes from a plugin, because it brings a dependency. Content customizes the image only through materials, VFX, screen effects and UI Shaders.

## Scene and frame packet

```cpp
struct MeshInstanceDesc {
    Handle<Mesh>                         mesh;
    Span<const Handle<MaterialInstance>> materials;    // One per material slot
    Affine3                              transform;
    Deformation                          deformation;  // Static, Skinned, Cloth, Foliage
    SkinHandle                           skin;         // Required for Skinned
    LodGroupHandle                       lod_group;    // Optional
    Vec4                                 custom;       // Free value for materials
    i8                                   sort_priority = 0;   // Transparent objects only
    InstanceFlags                        flags;        // Visible, CastShadow, Static, ReceiveDecals, NoWind, ...
#if WG_ENABLE_NON_RETAIL
    u64                                  editor_id = 0;
#endif
};
```

**One instance type covers all meshes.** The instance chooses its [deformation](render-geometry.md#deformation), and the mesh only states what data it has.

A `FramePacket` contains arrays of added, changed and removed objects, transforms, bones with their bounds, lights, decals, fog volumes, flares, light group values and [effects](render-vfx.md#instances). It also holds the camera, the [environment](render-atmosphere.md#environment), post-process settings, active screen effects and the shapes of [debug draw](#debug-draw). **Each scene has two packets.** Simulation fills one while rendering reads the other, so its contents live [until the end of the next frame](runtime.md#shared-data). **All packets take their memory in pages from one pool** of up to `packet_memory_mb` and return it when they are filled again. Small scenes therefore need little memory, and the pool grows only to the largest need so far. If it is full, simulation sends the missing changes again in the next frames, and the log names the setting.

1. **Collect.** ECS systems visit changed chunks in parallel. Each job writes into its own block, without locks or merging.
2. **Begin.** `RenderSystem::begin_frame(graph)` uploads geometry and materials, which all scenes share.
3. **Apply.** `RenderScene::apply(packet, graph)` runs once in the next frame. It processes removals, additions, then changes, and [uploads](render-geometry.md#uploads) them.
4. **Render.** Each renderer of the frame draws the scene.

```cpp
WG_TRY(render_system.begin_frame(graph));
WG_TRY(scene.apply(packet, graph));
WG_TRY(main_renderer.render(main_context));
WG_TRY(preview_renderer.render(preview_context));
```

- A new object receives its handle at once and appears when the packet is applied. Handles are managed apart from the data that rendering reads, and are reused only after their removal was applied.
- Samples without `runtime` can fill and apply a packet in the same frame.
- **Apply every packet**, even if nothing is drawn, for example while the window is minimized. Changes would be lost otherwise.
- **Create and destroy meshes, textures and materials only between frames**, as the asset system does. Debug and Development check this.
- At most one transform per instance and packet. Debug and Development check this.
- Assets must be [ready](asset.md#records-and-handles) before an instance uses them and stay loaded until its removal was applied, which [delayed release](asset.md#lifetime-and-memory) ensures. The scene does not retain them.
- `editor_id` exists only for scenes created for the editor and never reaches the GPU. Picking reads the instance index from the GPU, for opaque objects from the [G-buffer](render-lighting.md#g-buffer), and looks up the ID on the CPU.

**Work of the scene runs once per frame.** Skinning, cloth and particle simulation run inside the first renderer that draws the scene, which should be the main view. Later renderers of the frame reuse the results.

## Frame

| Job | Type | Work |
| --- | --- | --- |
| `render_begin` | Main thread | Swap the packets and request the [streaming levels](render-lod.md#streaming) chosen in the previous frame |
| `render_apply` | Single | Update scene tables and draw groups, prepare uploads |
| `render_prepare` | Single | Choose [streaming levels](render-lod.md#streaming). Culling and sorting [transparent objects](render-geometry.md#transparent-objects), lights, decals and [shadow tiles](render-lighting.md#shadows) move here once `render_build` takes too long |
| `render_build` | Single | Call active scene renderers, compose [game overlays](#game-ui), add the [debug UI](#debug-ui), compile the graph |
| `render_record` | Parallel | [Record batches](rdg.md#recording), at most `FrameRendererDesc::max_batch_count` |
| `render_submit` | Single | Submit and present |

The [frame file](runtime.md#files) orders these jobs. They draw the packet of the previous frame **while the next simulation runs**. A packet contains everything rendering needs from the simulation. Systems in the `frame` list [fill it](simulation.md#collecting-for-rendering).

`RendererDeferred` runs [these passes](render-deferred.md#passes), in short:

```text
Scene → Visibility → G-buffer, decals → Lighting → Sky, fog → Transparent
→ TAA or FSR → Lens, tone mapping, screen effects → Debug draw → Game UI → Debug UI
```

`RendererPreview` uses depth, forward opaque, transparent, tone mapping and debug draw.

## Game UI

Each view consumes immutable [context-owned UI packets](ui.md#packet-ownership) independently of the scene `FramePacket`. Match world planes and projected anchors to the scene, view and frame before using the camera. Skip unmatched world-dependent draws. A screen-only menu needs only an output target and viewport. Previews opt in explicitly.

Keep `RenderContext` scene-specific. During `render_build`, the host adds a separate RDG overlay pass using the target, viewport and ordered UI packet views. When no scene is active, clear the target and run this pass without a `Renderer`, camera or dummy scene. With a scene, project matched prompts before overlay composition. World planes stay in the scene renderer.

Rendering workers never access live widgets, models, layout caches or temporary text buffers. Pass UI packets directly to rendering without copying their contents into scene packets.

Reuse packet memory only after all CPU readers finish and uploads have copied the data. Retain referenced textures, font pages, shaders and GPU upload storage until the last submission using them retires.

- Draw world planes as transparent geometry with scene depth testing and no depth writes by default. Apply perspective and the requested facing mode per view.
- Project world-anchored 2D prompts with the matching unjittered camera. Draw them with the HUD at output resolution after debug draw and before debug UI. Keep overlays out of temporal history.
- Bind cooked font atlases, icons and [UI Shaders](shaders.md#graph-shaders) through RDG. Respect clip regions, draw order and frame retirement. Keep the embedded debug font independent of these assets.

## Debug draw

[`debug_draw`](debug-draw.md) supplies lines, shapes and text in the world. They arrive in the [frame packet](#scene-and-frame-packet). Every renderer draws them with its own camera, because they belong to a scene. The code is shared in `render`, so each renderer only adds it to its passes.

- **The pass runs on the output after screen effects and before the UI.** Antialiasing, tone mapping and exposure do not change the shapes.
- One instanced draw call covers all outlines or surfaces of one kind. The depth mode is part of each shape. The vertex shader creates the points, so there are no meshes.
- Lines become rectangles of the wanted width in pixels, because GPUs do not have to support wide lines.
- The pixel shader compares with the depth of the scene to hide or dim. This depth has the render resolution and moves slightly with TAA, so a small tolerance avoids flicker.
- Filled surfaces come first, then lines, then text. Text always faces the camera, has a fixed size in pixels and is centered above its position.
- Without shapes, there is no pass. A failure is logged once and skips it.
- It has its own shader, `engine/shaders/debug_draw_vs_ps.yaml` with `debug_draw_vs_ps.hlsl`. Text uses the [font of the debug UI](#shader).
- The pass and the arrays in the packet do not exist in Shipping. The shader stays in the library.

## Debug UI

[`debug_ui`](debug-ui.md) supplies the menu as a list of rectangles and letters. `RenderSystem` draws it, not a renderer. The menu therefore looks the same with every renderer and appears once per window, even with several views.

```cpp
#if WG_ENABLE_NON_RETAIL
struct DebugUiContext {
    rdg::RenderGraph&               graph;
    rdg::TextureRef                 target;   // Window, or the game view of the editor
    RenderTarget                    size;     // Size and format of the target
    Span<const debug_ui::DebugQuad> quads;    // Valid until the end of the frame
};

Status RenderSystem::render_debug_ui(const DebugUiContext& context);
#endif
```

```cpp
// render_build, after all renderers
WG_TRY(main_renderer.render(main_context));
#if WG_ENABLE_NON_RETAIL
WG_TRY(render_system.render_debug_ui({graph, image, window_target, debug_menu.get_quads()}));
#endif
```

- **It adds one raster pass** named `debug_ui`, which keeps the contents of the target and blends over them. It is the last pass on this target before presentation.
- **It draws at the resolution of the target.** Render scale, antialiasing, tone mapping and screen effects do not change the text.
- The list is copied into the [data of the frame](rhi.md#submission-and-frames). One draw call covers all quads, with six vertices per instance.
- **An empty list adds no pass.**
- The list belongs to the current frame, unlike the [packet](runtime.md#shared-data), which shows the previous simulation. It is complete before `render_build` and needs no second copy.
- A failure is logged once and skips the pass. The image of the game is still shown.
- Lines and shapes in the world are not part of it. They belong to [debug draw](#debug-draw).

### Shader

The debug UI has its own shader, `engine/shaders/debug_ui_vs_ps.yaml` with `debug_ui_vs_ps.hlsl`. It shares no pass, option or pipeline with other shaders and can change without affecting them.

```yaml
shader: debug_ui

structs:
  Quad:
    position: uint      # x and y in pixels, 16 bits each
    size: uint          # Width and height, 16 bits each
    color: uint         # sRGB with alpha, 8 bits each
    glyph: uint         # Character code, zero fills the rectangle
  Params:
    pixel_to_clip: float2
    is_srgb_target: uint # The target encodes sRGB itself

constants: Params

bindings:
  set1:
    quads: StructuredBuffer<Quad>

passes:
  debug_ui:
    vertex: debug_ui_vs
    pixel: debug_ui_ps
    state: { topology: triangle_list, cull: none, depth: disabled, blend: alpha }
```

- The vertex shader reads one quad per instance. The pixel shader tests one bit of the letter, or fills the rectangle.
- **The font is part of the shader**, in the shared include `debug_font.hlsl`: 95 ASCII letters of 8×16 pixels, about 1.5 KB. No texture or asset is needed, so the menu works while assets load or fail.
- It is an ordinary engine shader and stays in the library of Shipping, because it is only a few kilobytes. The pass, its pipeline and the menu do not exist there.
- `RenderSystem` creates the pipeline with the first visible menu, and again if the format of the target changes.

## Settings

| Kind | Examples | Changes |
| --- | --- | --- |
| Limits, set by the game | Instances, lights, geometry memory, shadow atlas | After a restart |
| Player quality, marked `user`. The render scale is also [`live`](config.md#live-settings) | Antialiasing, render scale, VSync, shadow and texture quality | At runtime |
| `PostProcessSettings` | Exposure, bloom, ambient occlusion | Every frame, given in the context |

```text
struct RendererSettings [settings("render")] {
    max_instances:          u32 = 131072 [max(131072)];   // 17 bits in the G-buffer
    max_visible_draws:      u32 = 262144;                 // Camera and shadow tiles together
    max_transparent_draws:  u32 = 4096;
    max_draw_groups:        u32 = 16384;
    max_meshes:             u32 = 8192;
    max_textures:           u32 = 8192;
    max_materials:          u32 = 1024;                   // Material graphs with their pipelines
    max_material_instances: u32 = 16384;
    max_lights:             u32 = 4096;
    max_fake_lights:        u32 = 1024;
    max_decals:             u32 = 4096;
    max_visible_decals:     u32 = 1024;
    max_flares:             u32 = 1024;
    max_probes:             u32 = 262144;
    max_probe_volumes:      u32 = 1024;
    max_reflection_probes:  u32 = 64;
    max_fog_volumes:        u32 = 256;
    shadow_atlas_size:      u32 = 4096;
    max_shadow_tiles_per_frame: u32 = 16;
    geometry_memory_mb:     u32 = 512;
    deformed_memory_mb:     u32 = 64;
    upload_mb_per_frame:    u32 = 8;
    packet_memory_mb:       u32 = 128;                    // Limit for the packets of all scenes
    anti_aliasing:          AntiAliasing = Taa [user, live];   // None, Taa, Fsr
    render_scale:           f32 = 1.0 [range(0.5, 2), user, live];
    shadow_quality:         Quality = High [user, live];
    ambient_occlusion:      Quality = High [user, live];
    reflection_quality:     Quality = High [user, live];
    fog_quality:            Quality = High [user, live];
    cloud_quality:          Quality = High [user, live];
    texture_quality:        Quality = High [user];
    motion_blur:            bool = true [user, live];
    film_grain:             bool = true [user, live];
    vsync:                  bool = true [user];
}
```

`RenderSystemDesc::live_settings` points to the source of the live fields.

`get_frame_data_size(settings)` returns the memory for data that the CPU writes in each frame. Pass it to the [device](rhi.md), so higher limits also get a larger budget.

All limits come from [configuration](config.md) and never grow while running. World streaming keeps the working set within them. The editor uses larger values, except for `max_instances`.

## Failures

| Problem | Result |
| --- | --- |
| Limit of instances, materials or lights reached | The object is not added, `OutOfCapacity` and an error naming the setting |
| Geometry memory full | Finer LODs are not loaded. Base parts that do not fit fail to load |
| Skinned instance without a skin, too few bones or missing skin weights | Programming error, checked in Debug and Development |
| Graph cannot be built | `render` returns the status and the frame clears its target. The scene sends the data of this frame again |
| Pass of the debug UI or debug draw cannot be added | Logged once, the frame continues without it |
| Device lost | [Shut down normally](rhi.md#device-loss) |

## Delivery

| Step | Contents |
| --- | --- |
| M06 | `RenderSystem`, `RenderScene`, packets, `RendererPreview`, textures, meshes, materials, one directional light, basic streaming. The sample submits objects from C++ |
| M08 | Extraction from ECS, [debug draw](#debug-draw), [debug UI](#debug-ui) and `RendererDeferred` in the order below |
| M10 | Skinning, the first step of [animation](animation.md#delivery) |
| With their consumers | Cloth, foliage, VFX, HLOD and impostors |

`RendererDeferred` grows in these steps:

| # | Step | Needs |
| --- | --- | --- |
| 1 | G-buffer, lighting, tone mapping, debug panels and views, with direct draws | M06 |
| 2 | GPU culling, draw lists, occluders | 1 |
| 3 | TAA, exposure, bloom, ambient occlusion | 1 |
| 4 | View cells, shadows, light types | 2, 3 |
| 5 | Decals, fake lights, flares and sparkles | 3, 4 |
| 6 | Depth of field, motion blur, screen effects, post-process volumes | 3 |
| 7 | Baking of probes and cubemaps | 4 |
| 8 | Light probes, screen-space reflections, reflection probes | 3, 7 |
| 9 | Fog | 8 |
| 10 | Sky and clouds | 9 |
| 11 | FSR | 3 |

Only the contracts of later parts are fixed now. Implement nothing before its step.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Polymorphic renderer with one view | History, targets and passes have one owner. Several views need several renderers | Persistent views inside one renderer add another object and mix different pipelines |
| Packet applied to the scene | Works with several renderers and when nothing is drawn | Passing changes to `render` applies them twice or loses them |
| Built-in effects | Order, shared data and quality are controlled in one place. New effects need engine work | Effect plugins conflict over order, inputs and shared textures |
| Independent of ECS | Samples, tools and previews need no world. Extraction copies changed data | Reading components directly couples rendering to simulation |
| One instance type | One path for culling, drawing and picking | Separate types for static and skinned meshes double every operation |
| Fixed limits | Predictable memory and no hitches. The game must tune them | Growing buffers copy large data at unpredictable times |
| Debug UI drawn by `RenderSystem` | One pass for all renderers and views, always on top | Inside each renderer, every implementation would repeat it, and previews would show the menu |
| Font inside the debug UI shader | Works without assets, textures or uploads. ASCII only | A font texture allows more characters but can be missing exactly when the menu is needed |
| Parallel to the next simulation | Both can use nearly the whole frame. Adds [one frame of delay](runtime.md#delay) and a second packet | One after the other has less delay but adds up both times |

## References

- [Frame graph: extensible rendering architecture in Frostbite](https://www.gdcvault.com/play/1024612/FrameGraph-Extensible-Rendering-Architecture-in)
