# WMOGE milestones

Each milestone closes when its outcome can be demonstrated. Numbers indicate preferred order. Prerequisites apply to integration, so individual modules can start earlier when their dependencies are ready. Milestones have no fixed deadlines and are independent of release versions. Track tasks and progress in [GitHub Milestones](https://github.com/EgorOrachyov/wmoge/milestones).

```mermaid
flowchart LR
    M01 --> M02 --> M03
    M03 --> M04 --> M06 --> M07
    M03 --> M05
    M05 --> M08
    M07 --> M08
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
| [M06 · Asset pipeline](https://github.com/EgorOrachyov/wmoge/milestone/8) | M04 | Cook content, produce a manifest and packages, and stream assets asynchronously. Load individual DDC files through the same loading path in development. |
| [M07 · First world](https://github.com/EgorOrachyov/wmoge/milestone/9) | M06 | Stream a compiled scene into an ECS world, run its systems and unload it safely without a renderer. |
| [M08 · Rendered scene](https://github.com/EgorOrachyov/wmoge/milestone/10) | M05, M07 | Move a camera through a textured, lit 3D scene and observe the GPU-driven renderer update streamed resources. |
| [M09 · Editor foundation](https://github.com/EgorOrachyov/wmoge/milestone/11) | M08 | Edit a scene, enter play mode in a separate world and return to the editable scene. |
| [M10 · Interactive demo](https://github.com/EgorOrachyov/wmoge/milestone/12) | M08 | Play a sample that integrates input, physics, audio, animation and scripting. |

## Parallel work

- ECS foundations can begin after M02. M07 demonstrates their integration with streaming.
- M05 can run alongside M04, M06 and M07 because the triangle sample needs no `app`, `asset` or `render` module.
- Editor infrastructure can start before M08. After M08, the editor and playable sample can progress independently.
