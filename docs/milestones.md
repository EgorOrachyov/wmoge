# WMOGE milestones

Each milestone closes when its outcome can be demonstrated. Numbers indicate preferred order. Prerequisites apply to integration, so individual modules can start earlier when their dependencies are ready. Milestones have no fixed deadlines and are independent of release versions. Track tasks and progress in [GitHub Milestones](https://github.com/EgorOrachyov/wmoge/milestones).

The order builds a reliable foundation first, then renders cooked assets, then adds worlds and scenes.

```mermaid
flowchart LR
    M01 --> M02 --> M03
    M03 --> M04 --> M06
    M03 --> M05 --> M06
    M06 --> M07 --> M08
    M08 --> M09
    M08 --> M10
```

| Milestone | Requires | Demonstrable outcome |
| --- | --- | --- |
| [M01 · Project foundation](https://github.com/EgorOrachyov/wmoge/milestone/3) | None | Build minimal targets with shared presets, validate both linkage modes and consume the exported package from a separate project. CI passes. See [M01 scope](design/build-system.md#m01-scope). |
| [M02 · Runtime foundation](https://github.com/EgorOrachyov/wmoge/milestone/4) | M01 | A minimal program exercises memory management, containers, math and dependency injection. |
| [M03 · Platform and execution](https://github.com/EgorOrachyov/wmoge/milestone/5) | M02 | Open a window, read data asynchronously, decompress it and process work in parallel through the job scheduler. |
| [M04 · Data and application foundation](https://github.com/EgorOrachyov/wmoge/milestone/6) | M03 | Start an application from typed configuration using generated schemas and serialization. |
| [M05 · First frame](https://github.com/EgorOrachyov/wmoge/milestone/7) | M03 | Draw a procedural triangle through Vulkan and RDG using offline-compiled shaders in a standalone RHI sample. |
| [M06 · Asset pipeline](https://github.com/EgorOrachyov/wmoge/milestone/8) | M04, M05 | Import and cook mesh, texture and material assets, load them asynchronously and draw a textured, lit model. Packages and individual DDC files use the same loading path. No ECS or world is needed. |
| [M07 · First world](https://github.com/EgorOrachyov/wmoge/milestone/9) | M06 | Stream compiled scene and prefab assets into an ECS world, run its systems and unload it safely. This also works without a renderer. |
| [M08 · Rendered scene](https://github.com/EgorOrachyov/wmoge/milestone/10) | M07 | Move a camera through a textured, lit 3D scene while its resources stream. Then switch the same scene to GPU-driven rendering. |
| [M09 · Editor foundation](https://github.com/EgorOrachyov/wmoge/milestone/11) | M08 | Edit a scene, enter play mode in a separate world and return to the editable scene. |
| [M10 · Interactive demo](https://github.com/EgorOrachyov/wmoge/milestone/12) | M08 | Play a sample that integrates input, physics, audio, animation and scripting. |

## Contracts first

Work in this order within each milestone.

1. **Contracts.** Approve the design and settle what other systems rely on: public API, ownership, lifetime, threading, failure behavior and persistent formats.
2. **Simple implementation.** Implement the complete contract in the most direct way, including its checks, limits and requested tests.
3. **Demonstration.** Use it from a real consumer. Correct the contract now, while few systems depend on it.
4. **Optimization.** Improve the implementation behind the same contract when [measurements](engineering.md#performance-measurement-and-validation) justify it. This may happen after the milestone closes.

The [runtime contract](engineering.md#runtime-contract) is not an optimization. Explicit allocators, no heap allocation in steady frames, bounded storage and safe concurrency apply from the first version, because they are costly to add later.

| Milestone | Settle first | Optimize later |
| --- | --- | --- |
| M02 | Allocators, budgets, error handling, handles, containers, math conventions, service lifetime | Allocator contention, hash table layout, SIMD paths |
| M03 | Event order, paths, request and completion rules, job graphs, block format | Work stealing, native IO queues, further codecs |
| M04 | Schema language, type identity, versioning, generated code, settings, plugin registration | Generation speed, compact encodings |
| M05 | RHI resources, synchronization, submission, RDG passes, shader interface | Memory aliasing, async compute, pipeline caching |
| M06 | Asset identity, references, loading states, manifest, package layout, user package rules, [render contract](design/render.md), mesh, texture and material formats | Compression ratio, cooking speed, streaming priorities |
| M07 | Entity storage access, system order, [frame and time steps](design/runtime.md), [built-in components and rules for game code](design/simulation.md), world lifetime, [scene, region and prefab format](design/world.md), object IDs, [save format](design/save.md) | Chunk sizes, parallel instantiation |
| M08 | [Render extraction](design/simulation.md#collecting-for-rendering), rendering [parallel to simulation](design/runtime.md#frame), [input actions and layouts](design/input.md), [passes](design/render-deferred.md) and data of `RendererDeferred` | GPU culling, indirect draws, level of detail |

M08 includes GPU culling and indirect draws in its outcome, after the direct path works. Settle the contracts of M09 and M10 during their designs.

## Parallel work

- M04 and M05 can run in parallel. The triangle sample needs no `app`, `plugin`, `asset` or `render` module. It links the Vulkan plugin directly.
- ECS foundations can begin after M02. M07 demonstrates their integration with streaming.
- M06 introduces `render` with one light and a simple forward pass. Its sample submits objects directly from C++.
- [`input`](design/input.md#delivery) needs only modules up to M04, so it can start at any time. M08 uses it to move the camera, M09 for shortcuts.
- [`physics`](design/physics.md#delivery) needs no renderer up to triggers and can start after M07. Ragdolls wait for poses and skinned meshes.
- [`animation`](design/animation.md#delivery) can start with skinned meshes and clips. Graphs with root motion need the characters of `physics`.
- [`audio`](design/audio.md#delivery) needs only modules up to M06 for playing, mixing and streaming. Rooms and occlusion need the queries of `physics`.
- [`scripting`](design/scripting.md#delivery) can start with language, compiler and VM after M04. Its component needs M07.
- Editor infrastructure can start before M08. After M08, the editor and playable sample can progress independently.
