# Render materials

[Render](render.md) · [Geometry](render-geometry.md) · [Shaders](shaders.md#graph-shaders) · [Lighting](render-lighting.md) · [Assets](asset.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope

**A material controls only the look of a surface.** It never moves vertices, simulates particles or changes the whole image.

| Asset | Shader | Purpose |
| --- | --- | --- |
| `Material`, `MaterialInstance` | Pixel | Look of geometry, including particles |
| [`VfxEffect`](render-vfx.md) | Compute | Spawns, updates and kills particles |
| [`ScreenEffect`](render-post.md#screen-effects) | Compute | Color in, color out |
| [UI Shader](ui.md#custom-shaders) | Pixel | Appearance of a widget, including world UI |

Users author these assets as [graphs](shaders.md#graph-shaders). The engine owns the shaders around them.

## Material

```text
enum BlendMode    : u8 { Opaque, Cutout, Transparent, Additive }
enum ShadingModel : u8 { Lit, Unlit, Skin, Cloth, Foliage, ClearCoat, Hair }

asset Material {
    blend:          BlendMode = Opaque;
    shading:        ShadingModel = Lit;
    two_sided:      bool = false;
    cutout_texture: ref<Texture>;
    cutout_value:   f32 = 0.5 [range(0, 1)];
    particles:      bool = false;                // Can be used by VFX effects
    sparkles:       bool = false;                // Always a source of sparkles
    parameters:     array<MaterialParameter>;    // Name and one to four numbers
    textures:       array<MaterialTextureSlot>;  // Name, default texture, use, filter and wrap
    graph:          ShaderGraph [editor_only];
}
```

The graph is part of the asset file. Cooking turns it into shader code, stored as a [library](shaders.md#shader-library) beside the description. The first version implements `Lit` and `Unlit`.

- `particles` lets cooking create the extra pipeline for particles. An effect that uses a material without it is an error.
- `sparkles` marks bright parts such as bulbs for [automatic sparkles](render-post.md#flares-and-sparkles).

Every graph fills the same structure, regardless of the renderer:

```hlsl
struct Surface {
    float3 base_color;  float roughness;
    float3 normal;      float metallic;
    float3 emission;    float specular;
    float  occlusion;   float opacity;
    float2 custom;      // Meaning depends on the shading model
};
```

`RendererDeferred` writes it into the [G-buffer](render-lighting.md#g-buffer), which also defines the custom values. `RendererPreview` lights it directly with the same lighting functions. Emission is in nits.

Graphs can read UVs, vertex color, world position, normal, time and the custom value of the instance. Particle color and age are also available. They are white and zero for ordinary meshes.

### Graph

Graphs are written by hand as data until the [editor](shaders.md#delivery) exists. Nodes have unique names and can appear in any order.

```yaml
graph:
  nodes:
    - { name: albedo, type: texture, slot: color }
    - { name: tint, type: parameter, slot: tint }
    - name: tinted
      type: multiply
      inputs: [{ name: a, source: albedo.rgb }, { name: b, source: tint }]
  outputs:
    - { name: base_color, source: tinted }
    - { name: roughness, value: [0.8] }
```

- An input takes the `source`, a node with optional channels such as `albedo.rgb`, or a constant `value` of one to four numbers.
- A single number fits everywhere and is repeated in all channels. Other sizes must match.
- Outputs that are not set keep their defaults. Values are limited to their valid range.

| Nodes | Types |
| --- | --- |
| Slots | `parameter`, `texture`, `normal_map` |
| Surface | `uv`, `uv2`, `vertex_color`, `position`, `normal`, `time`, `custom`, `particle_color`, `particle_age` |
| Vectors | `constant`, `combine`, `dot`, `cross`, `length`, `distance`, `normalize` |
| Math | `add`, `subtract`, `multiply`, `divide`, `min`, `max`, `power`, `step`, `abs`, `floor`, `ceil`, `fraction`, `square_root`, `sine`, `cosine`, `saturate`, `one_minus`, `negate`, `lerp`, `clamp`, `smooth_step` |

A graph has at most 256 nodes and 32 texture samples that affect the result.

**Cutout.** Shadow and picking passes run no graphs. They read only the cutout texture and value, which therefore stay outside the graph.

## Instances

```text
asset MaterialInstance {
    parent:         ref<Material> [required];
    parameters:     array<ParameterOverride>;
    textures:       array<TextureOverride>;
    cutout_texture: ref<Texture>;                // Replaces the one of a Cutout material
}
```

- **Mesh instances accept only material instances**, never a material directly. There is one kind of handle everywhere, at the cost of a small file per material.
- An instance cannot change blend mode, shading model or graph, so it never needs a new pipeline.
- **Every instance has the same size on the GPU:** 64 floats and 16 textures, 320 bytes in total. The engine needs two numbers and one texture for cutouts and sparkles, so graphs can use 62 numbers and 15 textures. All of them live in one structured buffer. Cooking rejects graphs that need more.
- Textures are stored as [bindless indices](rhi.md#bindless-textures) with their sampler.
- Code can create instances with `RenderSystem::create_material_instance` and change parameters and textures by name through the frame packet. Use the `custom` value of a mesh instance for simple per-object changes such as damage.

## Passes

| `MaterialPass` | Shader | `RendererDeferred` | `RendererPreview` |
| --- | --- | --- | --- |
| `Depth` | Shared by all materials | Yes | Yes |
| `Shadow` | Shared by all materials | Yes | No |
| `Picking` | Shared, editor only | Transparent objects | Yes |
| `GBuffer` | Per material | Yes | No |
| `Forward` | Per material | No | Yes |
| `Transparent` | Per material | Yes | Yes |

Each renderer lists its passes. Cooking compiles only those needed by the renderers of the game, which the [project](app.md#project) names in `renderers`. Without the list, it compiles all. Development builds add those of the editor.

**Pipelines are created while loading.** A material is ready only when all its pipelines exist, so no frame waits for one. A graph has [up to four pipelines per pass](render-geometry.md#draw-groups), plus one for particles. Use few graphs with many instances.

### Pipelines at the start of the game

The driver compiles each pipeline when it is created for the first time. This can take longer than loading the rest of a level, so a packaged game does it once for everything:

1. The [manifest](asset.md#cooked-data) of the packages contains all materials and screen effects of the game.
2. The application loads the saved [cache of the driver](rhi.md#shaders-and-pipelines) before it creates the device.
3. `PipelineWarmup` loads them in small groups and creates their pipelines in background jobs. It reports the progress, so the game can show it.
4. The pipelines are released again. Levels create theirs from the cache of the driver, which is fast. Memory therefore does not grow with the size of the game.
5. The application saves the cache of the driver together with a key made of game build, graphics card and driver. **Later starts with the same key skip the work.**

A failure never stops the game. Missing, damaged or outdated cache files are ignored, and materials that cannot be loaded are reported in the log. In Development, the cache of the driver is saved as well, but the files of a project are not a complete list, so nothing is created in advance.

```text
DriverCache cache(allocator);
cache.load(files, "cache:/driver.wgcache");        // Before the device exists
DeviceDesc{ .pipeline_cache = cache.get_data() };

Fingerprint game = get_pipeline_key(package_source, render_system_desc);
if (!cache.is_complete(device, game)) {
    PipelineWarmup warmup(assets);                 // Call update() in every frame until is_done()
    cache.save(files, "cache:/driver.wgcache", device, &game);
}
```

`DriverCache` checks the file, because some drivers crash on damaged data. `DeviceCaps::driver_key` identifies graphics card and driver without revealing the backend.

## Textures

```text
enum TextureUse : u8 { Color, Normal, Mask, Hdr }

asset Texture {
    width:    u32;
    height:   u32;
    depth:    u32 = 1;
    layers:   u32 = 1;
    mips:     u32;
    base_mip: u32;           // Largest mip of the base part
    format:   TextureFormat;
    use:      TextureUse = Color;
    cube:     bool = false;
}
```

- `TextureUse` in the import settings selects compression and color space: BC7 with sRGB for colors, BC5 for normal maps, BC7 for masks and BC6H for HDR. `uncompressed` keeps all values for small images with sharp edges.
- The base part holds all mips up to 64 pixels. Larger ones are [streamed](render-lod.md#streaming), one per level. A compressed texture can only start at a mip made of whole blocks of four pixels, so cooking rounds the size and may enlarge the base part.
- **Mips average light, not stored numbers.** Colors are converted to linear light and weighted with their opacity. Normals are normalized again.
- Samplers come from a small fixed set of filter and wrap modes, `TextureFilter` and `TextureWrap`. Materials choose them, not textures.
- PNG, JPEG, TGA and HDR files can be imported, read by `stb_image`. Normal maps are expected with green pointing up, as in glTF. `flip_green` converts others.

## Tools

`material_tools` contains the graph, its checks, the generator and the processor. `texture_tools` imports and compresses textures. Both are headless development modules. Editors live in plugins.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Surface only | Depth, shadows and culling need no graphs, and any material works with any deformation | Vertex graphs are flexible but need shaders in every pass |
| Separate assets for materials, effects and screen effects | Each has a clear input, output and shader type | One material asset with domains mixes unrelated settings |
| Fixed output structure | One graph works in every renderer | Free outputs tie graphs to one pipeline |
| Fixed instance size | One buffer with simple indexing. Small materials waste some memory | Variable sizes save memory but need an allocator and byte offsets |
| Pipelines while loading | No hitches during play. Loading takes longer | Creating them on first use causes visible stalls |
| All pipelines once at the first start | Levels load fast from then on, and updates repeat the work. The first start takes longer | Keeping all pipelines in memory loads slightly faster but grows with every material. Compiling with each level makes its first visit slow |
