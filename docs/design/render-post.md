# Render post-processing

[Render](render.md) · [Deferred](render-deferred.md) · [Lighting](render-lighting.md) · [Materials](render-materials.md) · [Simulation](simulation.md#post-process-volumes) · [Shaders](shaders.md#graph-shaders)

**Status** — Approved design. Implemented except for the move of `anti_aliasing` to the settings of the player. See [decisions](#decisions).

Common effects are **built-in parts of `RendererDeferred`**, controlled by one struct. Projects add their own as [screen effects](#screen-effects). Simulation blends the settings of [volumes in the scene](simulation.md#post-process-volumes), for example one per room.

```cpp
struct PostProcessSettings {
    AmbientOcclusion ambient_occlusion;        // Strength, radius in meters
    Reflections      reflections;
    DepthOfField     depth_of_field;
    MotionBlur       motion_blur;
    Sparkles         sparkles;
    Exposure         exposure;
    Bloom            bloom;
    ToneMapping      tone_mapping;
    f32              chromatic_aberration, vignette, film_grain;
};

struct DepthOfField {
    bool enabled;
    f32  focus_distance;                       // Meters
    f32  f_stop;
    u32  blade_count;                          // Shape of the bokeh
};

struct MotionBlur {
    f32 shutter_time;                          // Seconds. Zero switches it off
    f32 max_radius;                            // Part of the image height
};

struct Exposure {
    ExposureMode mode;                         // Fixed, Automatic
    f32          ev;                           // EV100, used by Fixed
    f32          min_ev, max_ev;               // Limits of Automatic
    f32          compensation;                 // EV added to the result
    f32          speed_up, speed_down;         // EV per second
};

struct Bloom {
    f32             strength, radius;
    Handle<Texture> dirt_texture;              // Dirt on the lens
    f32             dirt_strength;
};

struct ToneMapping {
    ToneCurve       curve;
    f32             contrast, saturation;
    Handle<Texture> color_table;               // Optional, made by artists
};
```

The structs are shown in C++ for readability. They are defined in the schema `post_process.wgschema`, so scenes, the editor and the debug menu can use them.

Player quality settings limit these values. For example, low quality can disable reflections regardless of the room.

## Order

| Step | Resolution |
| --- | --- |
| Lighting, reflections, fog, transparent objects | Render |
| TAA | Render |
| FSR, instead of TAA | Render to output |
| Depth of field, motion blur, [flares](#flares-and-sparkles), exposure, bloom | After antialiasing |
| Screen effects before tone mapping | After antialiasing |
| Tone mapping, chromatic aberration, vignette, grain | Output |
| Screen effects after tone mapping | Output |
| [Debug draw](render.md#debug-draw), not in Shipping | Output |
| UI | Output |
| [Debug UI](render.md#debug-ui), not in Shipping | Output |

`render_scale` sets the relation between both resolutions. "After antialiasing" means the render resolution with TAA and the output resolution with FSR.

## Antialiasing and upscaling

**The player chooses `None`, `Taa` or `Fsr`** in the [renderer settings](render.md#settings), next to `render_scale`. It is not part of `PostProcessSettings`, because a volume must not drop the history when the camera enters a room. `RendererPreview` ignores the choice.

**TAA** is our own. It moves the camera by less than a pixel in a pattern of 8 positions and combines frames with motion vectors:

1. Take the motion of the nearest surface among the 3×3 neighbors.
2. Read the previous image there with a sharp filter.
3. Limit the old color to the range of the current neighbors. This removes ghosts.
4. Blend in a small part of the new image.

| Problem | Solution |
| --- | --- |
| Glass, particles | The transparent pass writes a **reactive mask**. The history counts less there |
| Newly visible surfaces | Comparison with the previous depth, which the history stores as alpha |
| Changed exposure | Scale the old image |
| New camera or size | `camera_cut` or the new size drops the history |
| Blurred textures | Shift mips slightly toward more detail |

**FSR 3** replaces TAA and upscales at the same time. Never run both. It uses the same inputs: color, depth, motion, camera offset, exposure and reactive mask. Use only its upscaler, not frame generation. Others such as DLSS or XeSS can use the same inputs later.

FSR is an optional plugin, so games without it contain none of its code. The application passes it to `RenderSystem::set_upscaler` with its shader library before it creates renderers. Each renderer then creates its own `Upscaler`, because it remembers the last images. Without the plugin, `Fsr` acts like `Taa`. `render_scale` never exceeds 1 with FSR.

The plugin contains only the HLSL headers of AMD and runs them in our render graph. Textures, barriers and pipelines therefore work like in all other passes, on every backend. The renderer moves the camera in `8 / scale²` positions and shifts mips by `log2(scale) - 1`.

Without FSR, tone mapping enlarges the image with a simple sharp filter. Good upscaling is the job of FSR.

## Ambient occlusion

Calculate GTAO at half resolution, filter it and enlarge it along depth edges. TAA removes the remaining noise. **It darkens only bounced light**, never direct light.

## Lens and camera

| Effect | Method |
| --- | --- |
| Depth of field | The blur follows from focus distance, `f_stop` and field of view. Near and far parts are blurred separately at half resolution and then combined. Near blur reaches over sharp objects, while sharp objects never spread |
| Motion blur | Find the strongest motion per tile and blur along it. The shutter time in seconds gives the same blur at 30 and 60 FPS. Players can switch it off. Nothing is blurred after a cut or while time stands still |
| Exposure | A histogram on the GPU ignores the extremes and moves slowly to the target. The CPU never reads it. A short copy writes the value into the view of the next frame |
| Bloom | Six smaller images down, then up again. **No threshold:** with physical units, bright things glow by themselves |

Set `min_ev` and `max_ev` in every dark place. Automatic exposure otherwise turns darkness into gray.

## Tone mapping

`color_lut_cs` combines tone curve, contrast, saturation and the color table into one 3D texture, only after a change. `tonemap_cs` applies it together with exposure, bloom, aberration, vignette and grain. Noise hides banding.

**The color table is a 2D texture** with N slices of N × N texels from left to right, for example 256 × 16. It maps finished sRGB colors to others, so artists can make it with any image editor. `ColorTableBlend` mixes a second table while the camera moves between two [volumes](simulation.md#post-process-volumes). The 3D texture is calculated again in each of these frames.

The curve is part of the texture, so several are possible without cost per pixel. The first version implements AgX. The curve of *Gran Turismo 7*, which is made for physical units, can follow. Compare both in a dark test room and check the license of its published code first.

## Flares and sparkles

Bright parts such as car lights, lamps or candles get an effect as if seen through a real lens.

| Source | Use | How |
| --- | --- | --- |
| **Placed** | Lamps, headlights, sun | `FlareDesc`, usually part of a prefab |
| **Automatic** | Candles, bulbs, bright reflections | `flares_cs` finds the center of bright pixels in tiles of 16 × 16 pixels |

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
    f32               intensity;               // Relative to the elements
    f32               cone_angle;              // Radians
};

struct Sparkles {
    Handle<Texture> shape;                     // Without one, a star with four rays
    f32             strength, size;
    f32             threshold;                 // Nits. Zero counts marked materials only
};
```

- **Materials marked [`sparkles`](render-materials.md#material)** always count as automatic sources. Artists control car lights and bulbs exactly in this way.
- Other pixels, such as flames, count above `threshold`.
- **Strength and position do not depend on the exposure.** The strength grows with the number of bright pixels up to four. The tile with the most of them shows one sparkle for itself and its neighbors, so nothing jumps while a lamp moves. Large surfaces, such as screens, show none.
- Flares are drawn at half resolution into their own texture, which tone mapping adds. The history of TAA never contains them.
- Placed flares are tested against depth. Both kinds fade smoothly, and fog dims them.
- Up to 512 sparkles are shown. One indirect draw contains all flares and sparkles.
- A flare is separate from its light, so distant cars can have flares without real lights.

## Screen effects

Users author screen effects as graphs. Each becomes one compute pass.

```text
enum ScreenEffectPoint : u8 { BeforeToneMapping, AfterToneMapping }

asset ScreenEffect {
    point:      ScreenEffectPoint = AfterToneMapping;
    parameters: array<MaterialParameter>;
    textures:   array<MaterialTextureSlot>;
    graph:      ShaderGraph [editor_only];
}
```

```hlsl
float3 evaluate_screen_effect(ScreenInput input);   // Generated from the graph
```

| The graph can | Allows |
| --- | --- |
| Sample the image at any position | Distortion |
| Read depth, and in `RendererDeferred` also the normal | Outlines, scan effects |
| Read textures, time and parameters | Blood, dirt, noise |
| Use `blur_disk_8`, `blur_line_8` and the same with 16 or 32 samples | Custom bokeh, radial blur |

```cpp
struct ActiveScreenEffect {
    Handle<ScreenEffect>    effect;
    Span<const EffectValue> parameters;        // Overrides by name
    f32                     strength;          // Mixed with the image. Zero skips the pass
    i8                      priority;
};
```

- Effects of the same point run in order of `priority`.
- **The number of samples is fixed**, so a graph cannot hang the GPU. A graph can read at most 128 samples and have 64 numbers and 16 textures. At most 16 effects are active at once.
- Simulation keeps the active effects in the [world data](simulation.md#collecting-for-rendering) `ScreenEffects`. Without simulation, `FramePacket::set_screen_effects` copies them.
- `samples/render` contains `damage` and `distortion` as examples. Chromatic aberration and bokeh are built in, because most games need them.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Built-in effects | They share history, resolution and order. Tuned as a whole | Plugins conflict over order and inputs |
| One settings struct | Easy to blend, store and edit | Settings per effect need a system to find and combine them |
| Only the shaders of FSR in our render graph | No second way to create textures, barriers and pipelines, which also works on other backends | The library of AMD with its Vulkan backend manages its own memory and descriptors and allocates on the CPU |
| Own TAA without upscaling, optional FSR | Works without dependencies and stays simple | An own upscaler repeats the work of FSR. FSR alone adds a dependency from the start |
| Fixed `render_scale` | Simple, and no game needs more yet. The player must choose a scale that is fast enough | Dynamic resolution keeps the frame rate but touches nearly every pass. It waits until a real scene misses its frame rate |
| Depth of field after antialiasing | The blur works on a stable image | Before it, the blur flickers and small highlights disappear |
| Bloom without threshold | Fits physical units and has no hard edges. Needs correct brightness in content | A threshold is easy to understand but cuts colors off |
| Color table in one texture | Curve and grading cost one read per pixel | Calculating them per pixel costs more with every option |
| Sparkles from marked materials | Artists decide, and wet floors do not glitter everywhere | Brightness alone needs no setup but finds unwanted places |
| Flares apart from lights | Any object can have one. Simulation keeps both in place | A flare field in the light is convenient but forces a real light |
| Screen effects as compute shaders | Simple contract that cannot break other passes | Full access to the graph is flexible but exposes internals |

## References

- [Practical Realtime Strategies for Accurate Indirect Occlusion](https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf)
- [AMD FidelityFX Super Resolution 3 upscaler](https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-upscaler/)
- [Physically Based Tone Mapping in Gran Turismo 7 — SIGGRAPH 2025](https://blog.selfshadow.com/publications/s2025-shading-course/)
