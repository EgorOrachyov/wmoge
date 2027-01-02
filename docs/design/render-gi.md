# Render GI

[Render](render.md) · [Lighting](render-lighting.md) · [LOD](render-lod.md) · [Assets](asset.md#derived-assets)

**Status** — Approved design, implemented. See [decisions](#decisions).

**Direct light is calculated in real time. Only bounced light is baked**, into light probes. There are no lightmaps.

## Probe volumes

```text
component ProbeVolume {                        // Of a static node
    size:           Vec3;
    spacing:        f32 = 1.0;                 // Meters
    priority:       i32;
    blend_distance: f32 = 0.5;
}
```

The node gives center and rotation, which is allowed only around the vertical axis. Place about one volume per room. Each contains a regular grid of probes that store light from all directions as four values per color, known as L1 spherical harmonics. Probes light static and moving objects alike.

| Problem | Solution |
| --- | --- |
| Light from the next room | Separate volumes. The blend zone lies inside the volume and is thinner than the wall. Let the volume reach into the wall by this distance, or the wall gets less light |
| Probe inside a wall | Detected while baking and filled from valid neighbors |
| Probe exactly on a wall | Moved 5 cm in front of it while baking |
| Point close to a wall | Read 10 cm away from the surface |

A pixel finds its volumes through the [view cells](render-lighting.md#view-cells) and uses at most two, those with the highest priority. An L-shaped room gets two overlapping volumes. Outside all volumes, the ambient light of the [environment](render-atmosphere.md#environment) applies.

**One 3D atlas** per scene holds the current light of all loaded volumes, limited by `max_probes`. The default of 262,144 takes about 6 MB, allocated with the first volume. Without free space, a volume reports an error and its room gets the ambient light.

## Light groups

**Each light group is baked separately and added at runtime.** If the power fails, the bounced light of the lamps disappears too.

```text
current light = sum of group color × baked values of the group
```

- A scene has up to 8 groups. `LightGroups` in the frame packet changes their color and brightness. This is exact, because light adds up.
- Groups change only baked light. The game dims the real lights itself.
- `light_groups_cs` writes the sum into the three 3D textures of the atlas, only for volumes whose groups have changed, up to 64 in one frame. Materials, fog and particles read these textures.
- Glowing materials belong to the group of their `MeshRenderer`. Group 7 is the sky, baked with a brightness of one. The [environment](render-atmosphere.md#environment) gives its color.
- 10,000 probes with 5 groups take about 1.2 MB.

`Light::bake` selects what probes contain:

| `LightBake` | Direct light | Bounced light | Use |
| --- | --- | --- | --- |
| `None` | Real time | — | Moving lights such as the flashlight |
| `Indirect` | Real time | Baked | Lamps |
| `Full` | Baked | Baked | Small static fill lights without runtime cost |

Only lights of `static` nodes are baked. A `Full` light of a node that can move is treated as `Indirect`, so it never loses its direct light.

## Baking

The development plugin `light_baking` with [`RendererBaking`](render.md#renderer) traces paths in compute shaders. It needs a GPU but no ray tracing hardware.

1. Collect static objects, lights and volumes of the scene.
2. Render each material instance into small color and emission textures. The tracer then needs no graphs, and meshes need no second UV set.
3. Trace paths with several bounces from every probe. Keep the light of each group apart in the same run, so more groups mainly cost memory.
4. Mark and fill invalid probes, then store the result.
5. Capture the cubemap of each [reflection probe](render-lighting.md#reflections), stored relative to its own light.

| Part | Method |
| --- | --- |
| Search | One bounding volume hierarchy over all triangles, built on the CPU and read by a compute shader |
| Path | Up to 8 reflections. At each one, a shadow ray tests one light, chosen at random by its strength there. All surfaces reflect evenly in all directions |
| Geometry | Mesh LOD as seen from 3 m |
| Materials | 64 × 64 pixels of color, emission and holes for each instance. Transparent ones block no light |
| Steps | Parts of about 50 ms, so that the system stays usable and never resets the GPU |
| Reflections | 128 paths for each pixel, then one mip for each roughness. The sky counts as 100 nits |

Baking starts by hand with [`wmoge_asset_tool bake`](../development.md#assets) or while cooking and packaging. The results are [derived assets](asset.md#derived-assets) of the file with the probe and stream with its [region](world.md#loading-regions). Light crosses the borders of regions, so **each change of a static object, light or volume bakes all volumes of the scene again**. The editor marks them as outdated.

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
| Own compute path tracer | Runs on every supported GPU. Slower than ray tracing hardware | Hardware ray tracing is deferred in the RHI. Libraries such as Embree trace on the CPU and add a dependency |
