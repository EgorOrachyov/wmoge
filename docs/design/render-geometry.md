# Render geometry

[Render](render.md) · [Materials](render-materials.md) · [LOD](render-lod.md) · [RHI](rhi.md#binding) · [Assets](asset.md)

**Status** — Static meshes, uploads, draw groups and instance culling on the GPU are approved and implemented. The [meshlet extension](#meshlets) is proposed in [#184](https://github.com/EgorOrachyov/wmoge/issues/184). See [decisions](#decisions).

This document covers meshes, the scene on the GPU, uploads, culling and drawing.

## Mesh

```text
enum VertexFormat : u8 {
    Static, StaticColorUv2,
    Foliage,
    Skinned4, Skinned4Uv2, Skinned8, Skinned8Uv2,
    Cloth,
}

asset Mesh {
    format: VertexFormat = Static;
    bounds: MeshBounds;
    slots:  array<MeshSlot>;
    lods:   array<MeshLod>;                      // Fine to coarse
}

struct MeshSlot {
    name:     string_id;
    material: ref<MaterialInstance>;             // Used unless the object overrides it
}

struct MeshLod {
    screen_size:  f32;                           // Used below this part of the image height
    vertex_count: u32;
    index_count:  u32;
    submeshes:    array<SubMesh>;
}

struct SubMesh {
    first_index: u32;
    index_count: u32;
    slot:        u32;
    uv_density:  f32;                            // For mip selection
}
```

- A **submesh** is the part of a LOD that uses one material slot.
- **Each slot names its default material.** An object changes only [single slots](simulation.md#components). Default materials load with the mesh, even where all objects override them.
- **The vertex formats are a fixed list.** Skinned meshes have 4 or 8 bones per vertex and one or two UV sets. Foliage contains wind weights, and cloth has one format.
- **The mesh does not store how it is deformed**, only which data it contains. A mesh with skin weights can be drawn as static without any bones.
- Vertices and indices are [parts](asset.md#cooked-data) outside the schema. The coarsest LOD is the base part, and finer LODs are levels.
- Positions, other attributes and skin weights are separate streams, so depth passes read only positions.
- Each LOD has its own vertices, because a level must be usable without finer ones.

**Import.** `mesh_tools` reads glTF, FBX and OBJ files. Each object becomes one mesh.

- Objects named `rock_LOD0`, `rock_LOD1` and so on are the LODs of `rock`. `lod_reduction` sets the size on screen at which each takes over.
- The result uses [engine axes and units](math.md#conventions). `front` names the direction in which the source looks, by default +Z as in glTF. Transforms of the file are applied to the vertices.
- `vertex_data: Auto` picks the smallest format that holds the colors and UV sets of the source. Cooking reports data that the format drops.
- **Tangents come from the file.** If it has none, MikkTSpace calculates them, the method of Blender, Substance and most other programs. Baked normal maps then fit without seams.
- The materials of the slots are set in the mesh file by slot name, `materials: { glass: … }`. Cooking fails if one is missing. Importing again keeps them.
- **Files that refer to others are rejected**, such as `.gltf` with a separate `.bin`, because changes of such files would go unnoticed. Use `.glb`.

## Deformation

The engine provides a fixed list. Materials never move vertices.

| `Deformation` | Needs | Where vertices move |
| --- | --- | --- |
| `Static` | — | Nowhere |
| `Skinned` | Skin weights and a skin | Compute, separate vertices for each instance |
| `Cloth` | Cloth data | Compute, separate vertices for each instance |
| `Foliage` | Wind weights | Vertex shader with the engine's wind, because separate vertices for thousands of plants need too much memory |

**Skins.** `create_skin(bone_count)` reserves bone matrices in the scene. Several instances, such as body, clothes and head, can share one skin. [Animation](animation.md#skinned-meshes) supplies final matrices, already combined with the bind pose of the skeleton, so `render` knows no skeletons.

- Import puts the bones of the weights in the order of the skeleton. Meshes that share a skin therefore use the same skeleton. At most 256 bones keep an index in one byte.
- Objects [attached to a bone](animation.md#attachments), such as a weapon, are ordinary instances and need no skin.

Bones, transforms and **bounds of skins** all arrive in the [frame packet](render.md#scene-and-frame-packet), because animation can move vertices out of the bounds of the mesh.

The compute passes write into a shared buffer of deformed vertices with current and previous positions in one common layout. Later passes do not distinguish these from other vertices.

**All deformation code lives in `deformation.hlsl`.** No other shader calculates vertex positions:

```hlsl
Vertex get_vertex(DrawItem item, uint vertex_id);   // Current and previous position, normal, tangent, UVs
```

`DrawItem` is one entry of a [draw list](#draw-lists): instance, material instance and where the vertices of the LOD start. It has 16 bytes, so a shader finds its vertices without reading the mesh table.

It contains skinning, cloth, [wind](render-atmosphere.md#wind) and reading the vertex formats, which it selects with a branch. Skinning, depth, shadow, G-buffer, transparent and picking shaders include it, so their positions always match.

## GPU scene

All data stays on the GPU and only changes are uploaded.

| Shared by all scenes | Contents |
| --- | --- |
| Geometry | One large buffer each for positions, attributes, skin weights and 32-bit indices |
| Mesh table | On the CPU and the GPU. Bounds, LODs, submeshes and `first_loaded_lod` |
| Material table | One fixed-size entry per [material instance](render-materials.md#instances) |

| Per scene | Contents |
| --- | --- |
| Instances | Transform, previous transform, custom value, mesh, draw set, slots and flags. 144 bytes |
| Material slots | Material instance for each instance and slot |
| Deformed vertices, bones | Data of skinned and cloth instances |
| Lights, decals, probe volumes, fog volumes, flares, LOD groups | Compact arrays |
| Draw groups, draw sets | [Which draws an instance needs](#draw-groups) |
| Visibility | One bit per instance and view, from the last frame |

### Common set

**[Set 1](rhi.md#binding) contains only read-only data that material passes need.** It is the same for all of them and stays small. One shared declaration defines it, which shaders [include](shaders.md#shader-files).

| Binding | Contents |
| --- | --- |
| View | Camera, time, exposure, directional light, ambient light |
| Positions, attributes, deformed vertices | Input of [`get_vertex`](#deformation) |
| Instances, material slots, materials | Transform and surface |
| Lights, view cells | [Lighting](render-lighting.md#view-cells) |
| Shadow data, shadow atlas, shadow cascades | [Shadows](render-lighting.md#shadows) |

**Set 2 belongs to each shader.** It contains everything writable and everything that only some passes need, such as skin weights, bones, draw groups, visibility, decals, flares and the textures of probes, reflections and fog.

- Bindings are added with the effect that needs them.
- Passes before the shadows receive placeholder textures for the atlas and cascades, because a texture cannot be written and bound for reading at the same time. The set is therefore bound about twice per view.
- A pass still declares to [RDG](rdg.md) what it reads from this set.

The CPU keeps a compact copy of position and radius per instance for sorting and streaming, and a copy of each instance to upload it as a whole. Freed ranges and entries are reused only after the GPU has finished with them.

## Uploads

**One pipeline uploads all buffer data**, including vertices and indices:

```mermaid
flowchart LR
    Data[Packet or loaded part] --> Memory[Frame memory]
    Memory --> Shader[Update shader] --> Scene[GPU scene]
```

1. Copy the data into [frame memory](rhi.md#submission-and-frames), together with a list of targets.
2. A compute shader writes it into the persistent buffers. These are [imported](rdg.md#resources-across-frames) into the graph, so RDG adds the barriers.

- **Transforms** use their own shader. It moves the old transform to `previous` and stores the frame number. If the number is old, the object did not move and its motion is zero.
- An entry is 52 bytes, so 10,000 moving instances need about 0.5 MB per frame. Objects at rest cost nothing.
- A target occurs once per dispatch, because the order of writes inside it is undefined.
- **Budget.** `upload_mb_per_frame` limits additions and geometry. The rest waits for the next frame. Transforms always pass.
- **Texture pixels are the exception.** They use the [`Uploader`](rhi.md#uploads), because shaders cannot write block-compressed formats directly.

## Draw groups

**A draw group is one mesh LOD, one submesh and one material**, together with the deformation. It becomes a single instanced command in an indirect draw. Material here means the material graph. Instances with different parameters share a group, because each looks up its own [material instance](render-materials.md#instances).

```text
5,000 rocks, 1 submesh, 3 LODs, 40 material instances → 3 commands
```

- **Mirrored instances**, whose transform has a negative scale, have draw groups of their own, because their triangles wind the other way. One-sided materials draw them with a second pipeline that hides the other side. Two-sided materials need only the flag of the instance to turn the normal.
- **A draw set** lists all groups of one mesh with its material graphs. Instances with the same combination share it and store only its number. Sets and groups change only when new combinations appear.
- Groups are sorted by pipeline. **The CPU issues one indirect draw per pipeline** and pass.
- Skinned instances join groups like others, because each one stores where its vertices are.
- Vertices are fetched by the shader. Each entry of the draw list names the instance and its material instance.

| Pass | Pipelines |
| --- | --- |
| Occluder depth | 3: one-sided, mirrored, two-sided |
| Shadow, picking, depth of `RendererPreview` | 12 each: opaque or cutout, one-sided, mirrored or two-sided, foliage or not |
| G-buffer, forward, transparent | 2 per two-sided material graph: foliage or not. 4 per one-sided graph, because each also exists mirrored. One more for [particles](render-materials.md#material) |

### Draw lists

| Reserved at startup | Written by the GPU in each frame |
| --- | --- |
| One command per group, view and pass | Only groups with visible instances, packed together |
| One counter per pipeline | The number of commands that the indirect draw executes |
| One shared list of instances, `max_visible_draws` | Where each group starts |

`cull_cs` **counts** visible instances per group. `draw_lists_cs` then **sums** the counts to find where each group starts, and **writes** list and commands. Commands keep the same order in every frame, so surfaces at equal depth do not flicker. One run handles the camera and all shadow tiles that change.

If the list is full, the remaining objects are skipped and a warning names the setting.

## Culling

```text
Choose occluders → draw their depth → depth pyramid
→ test all instances → G-buffer, which completes the depth
```

**An occluder** was visible in the last frame, is large on screen, opaque and `Static` in its deformation. Moving doors qualify. Foliage, cutouts, characters and objects in a LOD transition do not.

- Occluders use their current position, so nothing disappears by mistake. A bad choice only costs time. After a camera cut, all large objects in view are candidates.
- The G-buffer tests for greater or equal, because depth is [reversed](math.md#conventions). It uses the same LOD and the same [position code](#deformation) as the occluder pass.
- The pyramid stores the farthest and the nearest depth. Culling needs the farthest, [reflections](render-lighting.md#reflections) the nearest. It is built again after the G-buffer for transparent objects and reflections.

`cull_cs` processes all instances for each view:

1. Skip hidden instances and those replaced by an [HLOD proxy](render-lod.md#hlod).
2. Test the bounds against the view.
3. Choose the LOD from the size on screen, but no finer than `first_loaded_lod`. Shadow views use the choice of the main view.
4. Test against the depth pyramid. Shadow views skip this.
5. Count the instance in its groups and remember that it is visible.

All opaque passes of a view share the resulting lists. Lists and commands are temporary RDG buffers.

### Transparent objects

They need drawing from back to front, which the CPU prepares while the renderer adds its passes:

1. Test position and radius against the view and choose the LOD. Transparent instances have their own list.
2. Sort by `sort_priority`, then by distance from far to near. Each particle emitter counts as one object.
3. Write one command per submesh in this order, at most `max_transparent_draws`.

`transparent_cull_cs` then tests each command against the depth pyramid and sets the instance count of hidden ones to zero. The order stays intact. Large or intersecting objects can still sort wrongly, which `sort_priority` can correct.

### Direct path

`RendererPreview` fills the same lists on the CPU and tests only against the view. `RendererDeferred` starts in the same way. This path remains the reference when GPU culling fails.

## Meshlets

**A meshlet is a cluster of triangles within one submesh of one LOD.** A cliff can pass the instance tests even when only its top is visible. The GPU can then reject the clusters below the ridge without splitting the cliff into more instances or materials.

### Cooking and residency

Import and reimport use the same meshlet settings. After transforms, tangents and vertex splits are final, `mesh_tools` runs [meshoptimizer](../dependencies.md#asset-import) separately on each submesh. The vertex and triangle limits must fit the mesh shader output budget. Choose the limits by measuring representative meshes. Include the settings in the cook key and invalidate cached data when the builder or layout changes.

| Owner | Cooked data |
| --- | --- |
| Submesh | First meshlet and count within its LOD. A zero count selects ordinary indexed drawing. |
| Meshlet | Ranges in the vertex remap and triangle list, a local bounding sphere and a normal cone with an apex, axis and cutoff. Mark unusable cones explicitly. |
| LOD part | Meshlet records, a remap from meshlet vertices to LOD vertices and triangles indexed into each meshlet's remap. Keep the original vertex streams and indices. |

With the same inputs, settings and builder revision, repeated cooks must produce identical meshlet data. Expanding the remap must reproduce the source triangles with their winding, attributes and material slots.

The loader checks ranges and indices before upload. Meshlet data becomes available with its LOD and stays alive until the last frame using it retires. No cluster depends on a finer LOD.

### Visibility per view

After [instance culling](#culling), the GPU tests the meshlets of each surviving instance and selected submesh. A shadow view uses the main view's LOD but tests its own casters, including those outside the camera. The occluder pass still draws whole submeshes to build depth before these tests.

| Test | Reject a meshlet only when |
| --- | --- |
| Frustum | Its transformed bounds lie wholly outside a view plane. Account for nonuniform scale. |
| Pixel | The conservative projection of its bounds covers no possible raster sample in the view's viewport. A cluster narrower than one pixel can still cover a sample. |
| Backface cone for shadows | The cone proves that the shadow pass would cull every triangle. Use the light direction for directional lights and the light position for local lights. Respect mirrored winding and the pass's cull mode. |
| Occlusion | The entire projected rectangle lies behind valid occluder depth. With reversed depth, the nearest point of the bounds must be strictly farther than the farthest depth across all covered pyramid texels. Shadow views skip this test. |

Skip projection tests when the camera is inside the bounds or the near plane prevents a conservative projection. Skip cone tests for two-sided materials, invalid cones or transforms that invalidate the cone. Deformed geometry without conservative bounds uses the original draw path. Transparent draws keep their [sorted order](#transparent-objects).

### Drawing visible meshlets

Both paths consume the same visibility result. Each surviving meshlet retains its instance, material instance and [draw group](#draw-groups). Different instances in one group can expose different triangles.

- With [mesh shaders](rhi.md#hardware-requirements), dispatch work for visible instance and meshlet pairs. Fetch attributes through the remap.
- Otherwise, compact the visible triangles into an index buffer. Preserve the instance identity for each compacted range when issuing indirect indexed draws.

Reserve temporary storage within the frame budget. If a group's output would overflow, draw that group once with its original indices and discard its partial meshlet output. Keep the [direct path](#direct-path) as a reference. Independent test switches, rejection counts and a view of surviving meshlets help compare both paths with instance culling alone.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Instanced indirect draws per group | Few commands even for many equal objects | One command per visible submesh is simpler but creates thousands of commands |
| Lists built by count, sum and write | Memory follows what is visible, and one run serves the camera and all shadow tiles. Three steps instead of one | Reserved ranges per group and view need one step but memory for the worst case |
| Occluders and one test | Every object is tested and drawn once. Some hidden pixels are shaded in the G-buffer | Drawing everything in two rounds hides more but doubles the depth and G-buffer passes |
| Vertex format as a branch | 2 or 4 pipelines per material graph and pass instead of one for each format | Pipelines per format avoid the branch but multiply loading time |
| Transparent objects sorted on the CPU | Exact order with simple code. Cost grows with their number | Sorting on the GPU scales better but makes order across pipelines hard |
| Small common set | All material passes share one binding, and it fits the limit of 16. Shaders repeat rarely used bindings in set 2 | Everything about the scene in set 1 exceeds the limit and mixes reading with writing |
| Persistent GPU scene | Cost follows changes, not scene size | Rebuilding instance data every frame is simple but wastes bandwidth |
| One upload path with a compute shader | Scattered updates need one dispatch, and geometry avoids sharing its buffer between queues. Uses graphics time | Many small copies are slow. Uploading geometry on the transfer queue needs ownership changes for a buffer in use |
| Fixed deformation list | Few shaders, shared depth pipelines and one skin cache. New kinds need engine work | Vertex graphs multiply shaders and break shared depth passes |
| Skinning in compute | Every pass reads finished vertices. Needs memory per instance | Skinning in the vertex shader repeats the work in each pass |
| Shared geometry buffers | Required for indirect draws across meshes. Needs an allocator for ranges | A buffer per mesh forces one draw call per mesh |

## References

- [GPU-driven rendering pipelines — SIGGRAPH 2015](https://advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf)
- [Mesh shading in Vulkan](https://www.khronos.org/blog/mesh-shading-for-vulkan)
