# Render GI

[Render](render.md) · [Lighting](render-lighting.md) · [LOD](render-lod.md) · [Assets](asset.md#derived-assets)

**Status** — Approved design. See [decisions](#decisions).

**Direct light is calculated in real time. Only bounced light is baked**, into light probes. There are no lightmaps.

## Probe volumes

```text
struct ProbeVolume {                           // Part of the scene
    center:         Vec3;
    size:           Vec3;
    rotation:       f32;                       // Radians, around the vertical axis
    spacing:        f32 = 1.0;                 // Meters
    priority:       i32;
    blend_distance: f32 = 0.5;
}
```

Place about one volume per room. Each contains a regular grid of probes that store light from all directions as four values per color, known as L1 spherical harmonics. Probes light static and moving objects alike.

| Problem | Solution |
| --- | --- |
| Light from the next room | Separate volumes. The blend zone lies inside the volume and is thinner than the wall |
| Probe inside a wall | Detected while baking and filled from valid neighbors |
| Point close to a wall | Read slightly away from the surface |

A pixel finds its volumes through the [view cells](render-lighting.md#view-cells) and uses at most two, those with the highest priority. An L-shaped room gets two overlapping volumes. Outside all volumes, the ambient light of the [environment](render-atmosphere.md#environment) applies.

**One 3D atlas** holds the current light of all loaded volumes, limited by `max_probes`. The default of 262,144 takes about 6 MB.

## Light groups

**Each light group is baked separately and added at runtime.** If the power fails, the bounced light of the lamps disappears too.

```text
current light = sum of group color × baked values of the group
```

- A scene has up to 8 groups. The frame packet changes their color and brightness. This is exact, because light adds up.
- `light_groups_cs` writes the sum into the three 3D textures of the atlas, only for volumes whose groups have changed. Materials, fog and particles read these textures.
- The sky and glowing materials belong to groups too.
- 10,000 probes with 5 groups take about 1.2 MB.

| `LightBake` | Direct light | Bounced light | Use |
| --- | --- | --- | --- |
| `None` | Real time | — | Moving lights such as the flashlight |
| `Indirect` | Real time | Baked | Lamps |
| `Full` | Baked | Baked | Small static fill lights without runtime cost |

Baked lights must not move.

## Baking

A development plugin with `RendererBaking` traces paths in compute shaders. It needs a GPU but no ray tracing hardware.

1. Collect static objects, lights and volumes of the scene.
2. Render each material instance into small color and emission textures. The tracer then needs no graphs, and meshes need no second UV set.
3. Trace paths with several bounces from every probe. Keep the light of each group apart in the same run, so more groups mainly cost memory.
4. Mark and fill invalid probes, then store the result.
5. Capture the cubemap of each [reflection probe](render-lighting.md#reflections), stored relative to its own light.

Baking starts by hand or while packaging. The results are [derived assets](asset.md#derived-assets) of the scene and stream with its [regions](world.md#loading-regions). The editor marks them as outdated when static objects or lights change.

## Limits

- **Moving objects do not change bounced light.** A closing door does not darken the next room unless the game dims its light group.
- **The flashlight has no real bounce.** Use a weak helper light at the point it hits.
- Small contact shadows come from [ambient occlusion](render-post.md#ambient-occlusion).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Baked probes | One method for static and moving objects, small and fast. Less fine detail | Lightmaps are sharper but need UVs, long bakes and a second method for characters. Dynamic GI needs ray tracing or much more engine work |
| Light groups | Lamps switch with their bounced light, which horror scenes need. Memory grows with the groups | One result cannot react. Several complete bakes allow only fixed states |
| Volumes per room | Simple protection against leaks in enclosed spaces. Needs placement by hand | One grid with visibility data per probe is automatic but larger and slower |
| Own compute path tracer | Runs on every supported GPU. Slower than ray tracing hardware | Hardware ray tracing is deferred in the RHI |
