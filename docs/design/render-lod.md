# Render LOD

[Render](render.md) · [Geometry](render-geometry.md) · [Materials](render-materials.md) · [Assets](asset.md#streaming) · [Schema](schema.md)

**Status** — Approved design. See [decisions](#decisions).

Three mechanisms keep detail where it is visible:

| Mechanism | Replaces | Data belongs to |
| --- | --- | --- |
| [Streaming](#streaming) | Mips of a texture, LODs of a mesh | The asset |
| [HLOD](#hlod) | Many static objects with one merged proxy | The scene |
| [Impostors](#impostors) | One distant mesh with images | The mesh, shared by all scenes |

## Streaming

Textures and meshes load a small base part first. `render` decides which [levels](asset.md#streaming) are worth loading.

**Choosing.** The CPU computes the wanted mip and LOD for the main view from distance, object size and `uv_density`.

- Check only a part of the instances per frame, for example one eighth. Streaming need not react at once.
- The highest demand for an asset counts and goes to `set_wanted_level`.
- Objects behind the camera ask for less, but not for nothing. Turning around then shows no blurred textures.
- `texture_quality` shifts the wanted mip.

Letting the GPU report the mips it used is more precise but costs time in the G-buffer pass. It can be added later behind the same contract.

**Changing levels**

| | More detail | Less detail |
| --- | --- | --- |
| Texture | Create a larger texture, upload the new mips, copy the others on the GPU, then update the material entries that use it | The same with a smaller texture |
| Mesh | Reserve a geometry range, [upload](render-geometry.md#uploads), then lower `first_loaded_lod` | Raise `first_loaded_lod`, then free the range |

Old data is freed after the GPU has finished with it. A texture briefly exists twice, so limit the changes per frame. If the [geometry memory](render.md#settings) is full, finer LODs [wait until others are released](asset.md#lifetime-and-memory).

## LOD groups

```cpp
struct LodGroupDesc {
    LodGroupHandle parent;
    Aabb           bounds;
    f32            switch_size;     // Screen size below which the proxy appears
};
```

A group contains detail instances and one or more proxy instances, marked with the flag `LodProxy`. It shows either the details or the proxy.

- The culling shader checks only an instance's own group and its parent. Cooking guarantees that a parent never switches before its children.
- If the details are not loaded, the proxy is shown regardless of size.
- **Shadow views use the choice of the main view**, so an object never casts the shadow of its proxy.
- Transitions are dithered over a short distance.
- Gameplay can switch off the proxy of a group when its details change, for example after a wall was destroyed.

The same mechanism serves several parts of one object that switch together.

## HLOD

HLOD replaces the static objects of an area with one merged mesh.

```text
struct HlodLevel {
    cell_size:      f32;                      // Meters, e.g. 64 and 256
    switch_size:    f32;
    triangle_ratio: f32 = 0.1;
    texture_size:   u32 = 1024;
}

struct HlodSettings {                         // Part of the scene
    enabled: bool = true;
    levels:  array<HlodLevel>;
}
```

**Areas** come from a regular grid or from regions drawn by hand, which take priority. A coarse cell contains whole cells of the finer level. **An area contains objects of one [region](world.md#scenes-and-regions) only**, so its proxy can replace that region while it is not active.

**Filter.** Bake only what is static, not excluded and uses a supported material. Opaque and cutout materials are supported. **Foliage is never part of HLOD.** Everything else stays a normal instance. The report lists what was skipped and why.

**Baking** happens when the scene is cooked:

1. Expand prefabs, filter objects and assign them to areas.
2. Merge the meshes of each area and simplify them.
3. Evaluate the materials on the GPU and store the result in one texture set. All proxies use one simple engine material.

The results are [derived assets](asset.md#derived-assets) of the scene with synthetic IDs from scene, level and area. They load and stream like any other mesh and texture. Each area is a separate entry in the cache, so moving a house rebuilds only its area and the coarser ones above.

The editor shows full detail and marks outdated HLOD. It builds in the background or when packaging. The proxies belong to the scene, so `world` keeps them available while a region is [not active](world.md#loading-regions).

## Impostors

An impostor shows a distant mesh as a flat quad with images from many directions. It suits trees and other foliage.

**Impostors are found automatically.** Nobody assigns them. Cooking computes a key for each combination of mesh and materials in the package:

```text
key = mesh + material graphs + textures + parameters
      without parameters marked as impostor tint
```

- **The same key means the same impostor**, in every scene. The number depends on how different the objects look, not on the number of instances.
- An instance finds its impostor through this key, so its materials always match. When a material changes at runtime, look up the key again.
- One color parameter per material can be marked as `impostor_tint`. The impostor stores where the tint applies, such as leaves but not the trunk, and the color comes from the instance.

| Safeguard | Effect |
| --- | --- |
| Mesh opts in through its import settings | Only suitable meshes get impostors |
| Material filter | Unsupported materials are skipped and reported |
| Limit of variants per mesh, 4 by default | Cooking reports what exceeds it |
| No matching impostor | The last mesh LOD stays visible |

Impostors are derived assets of the mesh. A scene lists those it uses as dependencies, so they load with it. For culling, an impostor is one more LOD with its own engine pipeline, so the scene API does not mention it. It stores base color, tint mask, normal and depth.

## Baking requirements

Evaluating materials needs a GPU on the machine that cooks. Finished results in the cache need none. Without a GPU, cooking a missing result is an error. Simplifying meshes needs a library, whose choice requires [approval](../engineering.md#dependencies-and-plugins).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| CPU chooses streaming levels | Simple, without readback. Ignores occlusion and unusual UVs in graphs | GPU feedback is exact but costs time per pixel |
| New texture for each change | Works with the RHI and frees memory immediately. Needs copies | Sparse textures avoid copies but are deferred in the RHI |
| HLOD belongs to the scene | Built, packaged and deleted with it, no stray files | Separate files need manual care and can be outdated |
| No foliage in HLOD | Merged trees look poor and cost much memory. Impostors handle distance | Merging everything needs only one system |
| Impostor key from content | Shared between scenes and always compatible | Assigning by hand causes mismatches. Belonging to scenes duplicates data |
