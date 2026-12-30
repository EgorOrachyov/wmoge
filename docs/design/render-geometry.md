# Render geometry

[Render](render.md) · [Materials](render-materials.md) · [LOD](render-lod.md) · [RHI](rhi.md#binding) · [Assets](asset.md)

**Status** — Approved design. See [decisions](#decisions).

This document covers meshes, the scene on the GPU, uploads, culling and drawing.

## Mesh

```text
flags MeshFlags    : u32 { SkinWeights, ClothData, WindWeights }
enum  VertexFormat : u8  { Standard, StandardColor, StandardUv2 }

asset Mesh {
    flags:            MeshFlags;
    format:           VertexFormat = Standard;
    bones_per_vertex: u8 = 4;                    // 4 or 8
    vertex_count:     u32;
    bounds:           Aabb;
    slots:            array<string_id>;          // Material slot names
    lods:             array<MeshLod>;            // Fine to coarse
}

struct MeshLod {
    screen_size: f32;                            // Used below this size
    submeshes:   array<SubMesh>;
}

struct SubMesh {
    first_index: u32;
    index_count: u32;
    slot:        u32;
    uv_density:  f32;                            // For mip selection
    bounds:      Aabb;
}
```

- A **submesh** is the part of a LOD that uses one material slot.
- **The mesh does not store how it is deformed**, only which data it contains. A mesh with skin weights can be drawn as static without any bones.
- Vertices and indices are [parts](asset.md#cooked-data) outside the schema. The coarsest LOD is the base part, and finer LODs are levels.
- Positions, other attributes and skin weights are separate streams, so depth passes read only positions.

## Deformation

The engine provides a fixed list. Materials never move vertices.

| `Deformation` | Needs | Where vertices move |
| --- | --- | --- |
| `Static` | — | Nowhere |
| `Skinned` | Skin weights and a skin | Compute, separate vertices for each instance |
| `Cloth` | Cloth data | Compute, separate vertices for each instance |
| `Foliage` | Wind weights | Vertex shader with the engine's wind, because separate vertices for thousands of plants need too much memory |

**Skins.** `create_skin(bone_count)` reserves bone matrices in the scene. Several instances, such as body, clothes and head, can share one skin. Animation supplies final matrices, already combined with the bind pose, so `render` knows no skeletons.

The compute passes write into a shared buffer of deformed vertices with current and previous positions. Later passes do not distinguish these from other vertices.

## GPU scene

All data stays on the GPU and only changes are uploaded.

| Shared by all scenes | Contents |
| --- | --- |
| Geometry | One large buffer each for positions, attributes, skin weights and 32-bit indices |
| Mesh table | Bounds, LODs, submeshes and `first_loaded_lod` |
| Material table | One fixed-size entry per [material instance](render-materials.md#instances) |

| Per scene | Contents |
| --- | --- |
| Instances | Transform, previous transform, custom value, mesh, slots and flags. 144 bytes |
| Material slots | Material instance for each instance and slot |
| Deformed vertices, bones | Data of skinned and cloth instances |
| Lights, probe volumes, fog volumes, flares, LOD groups | Compact arrays |
| Draw groups | Prepared commands and list ranges |

Bind these buffers as [set 1](rhi.md#binding). The CPU keeps a compact copy of position and radius per instance for sorting and streaming. Freed ranges and entries are reused only after the GPU has finished with them.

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

- When an instance is added, the CPU reserves room for it in the list of each group it can use. Groups change only when new combinations appear.
- Groups are sorted by pipeline. **The CPU issues one indirect draw per pipeline** and pass.
- Skinned instances join groups like others, because each one stores where its vertices are.
- Vertices are fetched by the shader. The instance number leads to the instance, its mesh and its material.

| Pass | Pipeline selected by |
| --- | --- |
| Depth, shadow, picking | Engine enums only: opaque or cutout, one- or two-sided, deformation and vertex format |
| G-buffer, forward, transparent | Shader of the material, vertex format and deformation |

## Culling

A compute shader processes all instances for each view:

1. Skip hidden instances and those replaced by an [HLOD proxy](render-lod.md#hlod).
2. Test the bounds against the view.
3. Choose the LOD from the size on screen, but no finer than `first_loaded_lod`. Shadow views use the choice of the main view.
4. Test against the depth pyramid.
5. Append the instance to the lists of its groups and increase their instance counts.

All opaque passes of a view share the resulting lists. Lists and commands are temporary RDG buffers, so each view and shadow map has its own.

**Occlusion uses two phases.** Draw what was visible in the last frame, build the depth pyramid, then test everything else against it. Objects that become visible appear in the same frame.

**Transparent objects** need drawing from back to front. The CPU sorts them, together with particle emitters, and draws them one by one.

`Preview` fills the same groups on the CPU and tests only against the view. It is also the reference when GPU culling fails.

## Meshlets

Meshlets are small clusters of up to about 100 triangles. They allow culling parts of a large mesh. Add them later under the same contract.

- Cooking splits each submesh into meshlets and stores bounds and orientation for each.
- The culling shader then tests meshlets after instances. GPUs with [mesh shaders](rhi.md#hardware-requirements) draw them directly. Others receive a compacted index list.
- Nothing changes for instances, materials or draw groups. Meshes need cooking again.

Decide with measurements on real scenes.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Instanced indirect draws per group | Few commands even for many equal objects. Needs reserved lists, and groups without visible instances leave empty commands | One command per visible submesh is simpler but creates thousands of commands |
| Persistent GPU scene | Cost follows changes, not scene size | Rebuilding instance data every frame is simple but wastes bandwidth |
| One upload path with a compute shader | Scattered updates need one dispatch, and geometry avoids sharing its buffer between queues. Uses graphics time | Many small copies are slow. Uploading geometry on the transfer queue needs ownership changes for a buffer in use |
| Fixed deformation list | Few shaders, shared depth pipelines and one skin cache. New kinds need engine work | Vertex graphs multiply shaders and break shared depth passes |
| Skinning in compute | Every pass reads finished vertices. Needs memory per instance | Skinning in the vertex shader repeats the work in each pass |
| Shared geometry buffers | Required for indirect draws across meshes. Needs an allocator for ranges | A buffer per mesh forces one draw call per mesh |

## References

- [GPU-driven rendering pipelines — SIGGRAPH 2015](https://advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf)
- [Mesh shading in Vulkan](https://www.khronos.org/blog/mesh-shading-for-vulkan)
