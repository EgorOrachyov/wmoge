# RDG

[Architecture](../architecture.md#rendering-pipeline) · [RHI](rhi.md) · [Jobs](jobs.md) · [Memory](memory.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`rdg` is one L3 runtime module under `engine/code/runtime/rdg/` and depends on `core` and `rhi`. A render graph describes the GPU work of one frame as a list of passes and the resources they use. From that list it derives barriers, resource lifetimes and unused passes. Public headers live under `include/wmoge/rdg/` and use namespace `wmoge::rdg`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `render_graph.hpp` | `RenderGraph` | Building, compiling, recording and submitting a frame |
| `pass.hpp` | `PassBuilder`, `PassContext` | Declaring the resources of a pass and recording its commands |
| `resources.hpp` | `TextureRef`, `BufferRef`, descriptors | Resources known to the graph |

| Concern | Owner |
| --- | --- |
| GPU objects, bindings and command recording | [`rhi`](rhi.md) |
| Which passes exist, pipelines, scene data, history textures | [`render`](render.md) |
| Uploads and streamed assets | [`Uploader`](rhi.md#uploads) and `asset` |
| Running work on several threads | The caller, usually through [`jobs`](jobs.md) |

`RenderGraph` is an ordinary object owned by `render` or a sample, not a service. The graph knows nothing about scenes, views or materials.

**First version.** Build on one thread and use only the graphics queue. Rendering is GPU-driven, so the number of passes does not grow with the number of objects. Defer parallel building, asynchronous compute, automatic reordering, memory sharing between different textures and declarations generated from shaders. The contract below allows each of them.

## Frame

```mermaid
flowchart LR
    Begin[begin] --> Build[Add passes · one thread]
    Build --> Compile[compile · one thread]
    Compile --> Record[record · one or more threads]
    Record --> Submit[submit · one thread]
```

Build the graph again every frame in C++. One graph covers all views and windows of the frame.

| Step | Work |
| --- | --- |
| `begin()` | Reset scratch memory and start an empty graph |
| Build | Create or import resources and add passes |
| `compile(desc)` | Remove unused passes, assign temporary resources, compute all barriers and split passes into batches |
| `record(batch, slot)` | Record one batch into its own command buffer |
| `submit(desc)` | Submit the batches in graph order and return a [`SubmitPoint`](rhi.md#submission-and-frames) |

All steps happen between the `begin_frame` and `end_frame` calls of the device.

## Passes

```cpp
const rdg::TextureRef hdr = graph.create_texture("hdr", hdr_desc);
const rdg::TextureRef output = graph.import_texture("backbuffer", acquired.texture, {
    .before = rhi::ResourceState::Undefined,
    .after  = rhi::ResourceState::Present,
});

// Earlier passes write hdr.

graph.add_pass(
    "tonemap",
    [&](rdg::PassBuilder& pass) {
        pass.read(hdr, rhi::ShaderStage::Pixel);
        pass.render_target(0, output, rhi::LoadOp::DontCare);
    },
    [=](rdg::PassContext& context) {
        rhi::CommandBuffer& cmd = context.get_command_buffer();
        cmd.bind_pipeline(pipeline);
        cmd.bind_resources(1, make_bindings(context.get_texture(hdr)));
        cmd.draw(3);
    }
);
```

The first function runs at once and **declares every resource the pass uses**. The second records its commands later. RDG copies it into scratch memory, so it must be trivially destructible. Everything it refers to must live until recording ends.

| Declaration | Use |
| --- | --- |
| `read(resource, stages)` | Shader reads, through a set or bindless |
| `write(resource, stages)` | Shader writes, including reads of the same resource. Always through a set |
| `render_target(slot, texture, load)` | Color output |
| `depth_target(texture, access, load)` | Depth and stencil, read-only or writable |
| `read_index(buffer)`, `read_indirect(buffer)` | Index data and indirect arguments |
| `copy_source(resource)`, `copy_destination(resource)` | Transfers |
| `keep()` | Never remove this pass |

- Shader and copy declarations accept a range of mips and layers, so a pass can read one mip and write the next.
- **Render targets.** RDG begins and ends rendering around the pass and sets the viewport and scissor to the full target. The pass can change both, for example for a tile of the shadow atlas. Targets use the first mip and take their clear values from the declaration.
- **Resolving.** `PassContext` turns a `TextureRef` or `BufferRef` into its RHI handle, or into the shader index of a texture. Resolving a resource that the pass did not declare is fatal in Debug and Development.
- **Views.** `PassContext` also returns the view of a declared range, for example to bind one mip. RDG creates and keeps the views of temporary textures. The owner of an imported texture creates the views of its parts.
- **Bindless reads.** A material pass that samples a graph texture, such as a shadow atlas, declares the read like any other pass.
- **No declaration needed.** Resources that stay readable during the whole frame, such as streamed textures and frame data, are used directly.

A `TextureRef` or `BufferRef` belongs to the graph of one frame and must not be stored.

## Order and overlap

**Passes run in the order the code adds them.** RDG inserts a barrier only where a pass depends on an earlier one. Two passes depend on each other if they use the same part of a resource and at least one writes it. Passes without a dependency get no barrier between them, so the GPU can overlap them.

- RDG may reorder independent passes. The first version keeps the written order. Code must not rely on the order of passes that share no declared resource.
- Two passes that write the same resource always depend on each other.
- Place all barriers of a pass in one call before it starts. Successive reads share one barrier that covers all of them.

**Unused passes.** Remove a pass if no remaining pass reads what it writes, unless it writes to an imported resource or calls `keep()`. Its record function then never runs.

## Resources

| Kind | Created by | Contents | Lifetime |
| --- | --- | --- | --- |
| Temporary | `create_texture`, `create_buffer` | Undefined at first use | Within one frame |
| Imported | Its owner, through the RHI | Kept, unless discarded | Controlled by its owner |

### Temporary resources

RDG owns them in a pool. After the last pass that uses a texture, a later pass in the same frame can receive the same one under another name. The first version reuses **whole textures** and does not share memory between different ones.

- A texture is reused only if format, size, mip and layer counts and usage are equal. RDG derives the usage from the declarations. A buffer can serve any smaller request.
- Contents are undefined at first use. Clear or completely overwrite the resource before reading it.
- RDG adds a barrier between the old and new user, even if their passes are otherwise independent. Without it they could overlap and corrupt each other. The pool remembers the last state across frames for the same reason.
- Destroy resources that have not been used for eight frames by default, for example after a window was resized. A full pool replaces the one that is unused for longest.

A temporary resource cannot outlive its frame or be turned into a persistent one.

### Resources across frames

**Every resource that lives longer than one frame must be imported explicitly.** Its owner creates it through the RHI and imports it in each frame that uses it. This applies to history textures, a persistent shadow atlas, scene buffers that the GPU modifies and swapchain images.

```cpp
const auto history = graph.import_texture("taa_history", m_history[previous], {
    .before = rhi::ResourceState::ShaderRead,
    .after  = rhi::ResourceState::ShaderRead,
});
const auto result = graph.import_texture("taa_result", m_history[current], {
    .before  = rhi::ResourceState::ShaderRead,
    .after   = rhi::ResourceState::ShaderRead,
    .discard = true,
});
```

- `before` is the state in which the resource arrives. `after` is the state in which RDG must leave it. RDG handles everything between them. Shader states also name their stages.
- With `discard`, the old contents are dropped, but RDG still waits for earlier work that used the resource. State the real `before` state. `Undefined` is only for new textures and freshly acquired swapchain images.
- Import a resource once per graph.
- In Debug and Development, RDG remembers the final state of each imported resource. If the next import states a different one, stop with an error that names the resource. An owner that changes the state outside RDG reports it with `set_known_state`.

Resources that no pass writes, such as geometry and streamed textures, stay in a read state permanently. They need no import.

## Recording

Compilation computes every barrier before recording starts. Recording therefore gives the same result on one thread or several.

| Mode | Use |
| --- | --- |
| Single thread (default) | One batch. `record_all(slot)` records the whole graph into one command buffer |
| Several threads | `compile` splits the passes into up to `max_batch_count` consecutive batches. Each is recorded into its own command buffer |

RDG does not depend on `jobs`. With several threads, a [parallel node](jobs.md#job-graphs) uses `get_batch_count()` as its item count and calls `record` for each batch with its worker index as the recording slot. No job waits for another.

```mermaid
flowchart LR
    Build[Build and compile · single] --> Record[Record batches · parallel]
    Record --> Submit[Submit and present · single]
```

Record functions can run at the same time and in any order. They must not modify shared data or depend on the effects of another record function. Prepare CPU data before recording.

Measure before recording on several threads. GPU-driven passes contain few commands, so one thread may be enough.

## Memory and failures

`RenderGraph` borrows an allocator and a `Device`. `initialize(desc)` reserves its scratch memory, 1 MiB by default, and the pool. Building and compiling then use only scratch memory. No heap allocation happens in steady frames. New textures appear only when the set of passes or their sizes change.

| Problem | Result |
| --- | --- |
| Scratch memory full | [Fatal](memory.md#scratchallocator), because a frame has a known upper bound |
| Creating a temporary resource fails | `compile` returns the status and nothing is recorded. Imported resources keep their `before` state |
| Device lost | Recording has no effect and `submit` returns `DeviceLost`. See [device loss](rhi.md#device-loss) |

After a failed `compile`, the caller can build a smaller graph in the same frame, for example one that only clears the swapchain image.

`shutdown` destroys the pool and must run before the device shuts down.

## Checks and diagnostics

Report these errors with the names of the pass and resource. They are fatal in Debug and Development.

- Reading a temporary resource that no earlier pass wrote
- Resolving a resource that the pass did not declare
- Declaring conflicting uses of the same range in one pass
- Using a reference from another graph
- Importing a resource twice or with a wrong `before` state

RDG cannot see undeclared bindless reads, because the shader only receives a number. Always take the index of a graph texture from `PassContext`.

Each pass becomes a named [region](rhi.md#diagnostics) for RenderDoc and GPU timing. `log_graph()` writes passes, removed passes, barriers and texture reuse to the log. Report the number of passes and barriers, pool memory and reused textures through [Core profiling](core.md#profiling).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Rebuild every frame | Passes can appear, disappear or change size freely. Costs some CPU time per pass | A cached graph is cheaper per frame but needs rules for every change |
| Build on one thread | Simple, and the pass count does not depend on the scene | Parallel building needs merge rules and is only useful for very large graphs |
| Explicit declarations in code | Works without shader tooling and is easy to read. A missing declaration is a bug | Generation from shaders avoids mistakes and can produce the same calls later |
| Written order, overlap without dependency | Predictable frames that are easy to debug. May miss a better order | Automatic reordering can remove barriers but makes frames harder to follow |
| Reuse whole textures | Needs nothing new from the RHI. Different sizes and formats use separate memory | Sharing memory saves more but needs heaps, placed resources and special barriers. The contract already allows it |
| Explicit import with both states | Nothing survives a frame by accident, and the state is visible in code. Owners must state it correctly | Remembering the state automatically saves two lines but hides the connection between frames |
| Barriers computed before recording | One or several threads give the same result | Computing them while recording forces a fixed order |
| No dependency on `jobs` | The same code runs in samples, tools and tests. The caller connects it to the job graph | Starting jobs inside RDG would require waiting inside a job |
| Graphics queue only | One order of work and no transfers between queues | Asynchronous compute can use idle GPU time but needs scheduling across queues |

## References

- [FrameGraph: Extensible Rendering Architecture in Frostbite](https://www.gdcvault.com/play/1024612/FrameGraph-Extensible-Rendering-Architecture-in)
- [Render graphs and Vulkan — a deep dive](https://themaister.net/blog/2017/08/15/render-graphs-and-vulkan-a-deep-dive/)
