# Render post-processing

[Render](render.md) · [Lighting](render-lighting.md) · [Materials](render-materials.md) · [Shaders](shaders.md#graph-shaders)

**Status** — Approved design. See [decisions](#decisions).

These effects are **built-in parts of `HighDef`**, controlled by one struct. Simulation can blend several versions of it, for example one per room.

```cpp
struct PostProcessSettings {
    AntiAliasing      anti_aliasing;           // None, Taa, Fsr
    AmbientOcclusion  ambient_occlusion;       // Radius, strength
    Reflections       reflections;
    Bloom             bloom;                   // Threshold, strength
    Exposure          exposure;                // Fixed or automatic, limits, speed
    ToneMapping       tone_mapping;            // Curve, contrast, saturation
    f32               vignette, film_grain;
};
```

Player quality settings limit these values. For example, low quality can disable reflections regardless of the room.

## Order

| Step | Resolution |
| --- | --- |
| Lighting, reflections, fog, transparent objects | Render |
| TAA or FSR | Render to output |
| Bloom, exposure, tone mapping, vignette, grain | Output |
| [Debug draw](render.md#debug-draw), not in Shipping | Output |
| UI | Output |
| [Debug UI](render.md#debug-ui), not in Shipping | Output |

`render_scale` sets the relation between both resolutions.

## Antialiasing and upscaling

- **TAA** is our own. It moves the camera by less than a pixel per frame and combines frames with motion vectors, which the [GPU scene](render-geometry.md#gpu-scene) provides.
- **FSR** replaces TAA and upscales at the same time. Never run both. It is a new dependency and needs [approval](../engineering.md#dependencies-and-plugins) first. Others such as DLSS or XeSS can use the same inputs later.
- `camera_cut` drops the history, for example when the view jumps to another camera.

## Ambient occlusion

Calculate GTAO at half resolution, then filter it. **It darkens only bounced light**, never direct light.

## Screen effects

Users author screen effects as graphs. Each becomes a compute shader with color in and color out.

```text
enum ScreenEffectPoint : u8 { BeforeToneMapping, AfterToneMapping }

asset ScreenEffect {
    point:      ScreenEffectPoint = AfterToneMapping;
    parameters: array<MaterialParameter>;
    textures:   array<TextureSlot>;
}
```

```hlsl
float4 evaluate_screen_effect(ScreenInput input);   // Generated from the graph
```

- The input contains color, UV, time and parameters. Depth can follow.
- `RenderContext` lists them as `ActiveScreenEffect` values with handle, parameters and strength. They run in the given order.
- Both points lie after upscaling, so effects work at output resolution.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Built-in effects | They share history, resolution and order. Tuned as a whole | Plugins conflict over order and inputs |
| One settings struct | Easy to blend, store and edit | Settings per effect need a system to find and combine them |
| Own TAA, optional FSR | Works without dependencies and stays under our control | FSR alone also covers antialiasing but adds a dependency from the start |
| Screen effects as compute shaders | Simple contract that cannot break other passes | Full access to the graph is flexible but exposes internals |

## References

- [Practical Realtime Strategies for Accurate Indirect Occlusion](https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf)
- [AMD FidelityFX Super Resolution](https://gpuopen.com/fidelityfx-superresolution-3/)
