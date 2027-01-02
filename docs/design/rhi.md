# RHI

[Architecture](../architecture.md#rendering-pipeline) · [Platform](platform.md#window-system) · [Memory](memory.md) · [Dependency audit](../dependencies.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`rhi` is one L1 runtime module under `engine/code/runtime/rhi/` and depends on `core` and `di`. It defines how the engine talks to the GPU. The Vulkan backend is the plugin `plugins/graphics/rhi_vulkan/`. Public headers live under `include/wmoge/rhi/` and use namespace `wmoge::rhi`. They never include Vulkan headers.

| Header | Type | Responsibility |
| --- | --- | --- |
| `device.hpp` | `Device` service | Resources, submission, frames and presentation |
| `command_buffer.hpp` | `CommandBuffer` | Recording of GPU commands |
| `resources.hpp`, `format.hpp` | Descriptors and handles | Buffers, textures, views, samplers and formats |
| `pipeline.hpp`, `shader.hpp` | Descriptors and handles | Pipelines, compiled shaders and their layout |
| `barrier.hpp` | `ResourceState`, barriers | Explicit synchronization |
| `submission.hpp` | `QueueType`, `SubmitPoint`, `Completion` | Queues, GPU progress and notifications |
| `swapchain.hpp` | `SurfaceDesc`, `SwapchainDesc` | Presentation to a window |
| `uploader.hpp` | `Uploader` service | Asynchronous uploads, built on the public API |
| `stats.hpp` | `DeviceStats`, `UploaderStats`, `MemoryStats` | [Statistics](#profiling-and-statistics) and their reporting |
| `validation.hpp` | `validate` | Descriptor checks shared by all backends |
| `null_device.hpp` | `NullDeviceDesc` | Configuration of the [null device](#diagnostics) |
| `rhi_services.hpp` | — | [Service declaration and registration](di.md#module-integration), including the null device |

| Concern | Owner |
| --- | --- |
| Pass order, barrier generation, transient textures | `rdg` |
| Pipeline variants, materials, per-frame scene data | [`render`](render.md) |
| Shader language, compilation, C++ bindings | [Shader toolchain](shaders.md) |
| Windows | [Platform](platform.md#window-system) |

Defer task shaders, ray tracing, variable rate shading, multisampling, memory aliasing, sparse resources, split passes and multiple GPUs until a consumer needs them.

## Hardware requirements

Require Vulkan 1.3 and the features below. There is no fallback path. macOS runs through MoltenVK as best effort and does not block M05.

| Area | Required beyond the Vulkan 1.3 core |
| --- | --- |
| Bindless | Runtime-sized, partially bound arrays that can be updated after binding, with non-uniform indexing of sampled textures |
| Indirect drawing | Multi-draw, GPU-written draw count, first instance and draw parameters in shaders |
| Shader data | Scalar block layout, so [shared structs](shaders.md#generated-code) match C++ |
| Textures | BC compression and anisotropic filtering |
| Shader writes | Writes to buffers and textures in pixel shaders. Vertex shaders with writable bindings are optional and otherwise `Unsupported` |

Use the first suitable discrete GPU, then any other suitable one. Configuration can select a GPU by name. With `needs_presentation`, a GPU must be able to present to the running window system. If none qualifies, `initialize` logs the missing features of each GPU and returns `Unsupported`. `DeviceCaps` reports limits and optional features. **Mesh shaders are optional.** Without them, creating a mesh shader returns `Unsupported`.

## Resources

Create resources from a `Desc` and address them by [typed handles](../architecture.md#handles-and-pools), such as `BufferHandle` and `TextureHandle`. The device owns their storage in pools whose capacities are fixed at startup. Resources have one logical owner and no reference counting.

```cpp
const Result<rhi::TextureHandle> texture = m_device.create_texture({
    .name   = "scene_color",
    .format = rhi::Format::Rgba16Float,
    .extent = {width, height, 1},
    .usage  = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
});
WG_TRY(texture.status());
```

- **Views.** Creating a texture also creates its default view. Extra views, such as a single mip, are explicit and end with their texture. Attachments and shader writes use the first mip of a view. Views keep the format of the texture. Buffers have no views and are bound by range. `get_desc(texture)` returns the size, format and usage of any texture, including swapchain images.
- **Names.** Every descriptor takes a debug name, compiled out in Shipping.
- **Initial state.** New textures start in the `Undefined` state and their contents are undefined.

**Lifetime.** Destroying a resource invalidates its handle at once. The device releases its memory and table slots when the GPU has finished every submission of the current frame. Command buffers never outlive their frame, so nothing recorded can still refer to it.

### Memory

| Kind | Use |
| --- | --- |
| `GpuOnly` | Textures, geometry and other data the CPU never touches |
| `Upload` | Persistently mapped, written in order by the CPU and never read by it |
| `Readback` | Persistently mapped, written by the GPU and read by the CPU |

One configurable budget covers all GPU memory for now. It is additionally limited by what the driver reports as available. Exceeding it returns `OutOfMemory`, so streaming can evict and retry. Separate limits come later. `get_memory_stats()` reports use per kind.

VMA stays private to the Vulkan plugin. Route its CPU allocations and the driver's allocation callbacks through the injected allocator under their own [memory domain](memory.md#domains-and-budgets).

## Binding

Shaders reach textures through one global bindless table and everything else through descriptor sets. **Bindless access is read-only and covers textures only.** Buffers and shader writes always use a set.

| Set | Contents | Filled by |
| --- | --- | --- |
| 0 | Bindless textures and samplers | Device |
| 1, 2 | Buffers, textures, samplers and writable resources of the pass | Caller |

The RHI gives sets 1 and 2 no meaning. `render` uses this layout for material passes such as depth, G-buffer, shadow maps and transparency.

| Slot | Contents | Changes |
| --- | --- | --- |
| Set 0 | Material textures and samplers | Never |
| Set 1, [common](render-geometry.md#common-set) | Read-only data of material passes: view, vertices, instances, materials, lights, shadows | About twice per view |
| Set 2, pass | Writable resources and everything else a shader needs | Per pass |
| Root constants | Small values such as the view index | Per draw command, direct or indirect |

System passes such as sky, fog and tone mapping use sets 1 and 2 for their own bindings.

**Data per draw.** Vulkan cannot change root constants between the draws of one indirect command. Each draw therefore carries an instance number, which the shader uses to look up its instance and material.

**Vertices** are fetched by shaders from a bound buffer. Only the index buffer has its own command, and pipelines have no vertex layout. Meshes drawn by one indirect command must share an index buffer, so `render` keeps geometry in large buffers.

### Bindless textures

The device binds set 0 for every command buffer. Binding 0 holds the textures and binding 1 the samplers. Shaders index both tables with 32-bit numbers.

- `get_shader_index(view)` and `get_shader_index(sampler)` return typed indices, so one cannot pass as the other in C++. A view or sampler keeps its index for its lifetime.
- **Capacities** are fixed at startup and default to 65,536 textures and 1,024 samplers. A full table returns `OutOfCapacity`.
- **Slot 0** of the texture table is a visible error texture, and slot 0 of the sampler table is a valid default. Zero-initialized data therefore fails visibly. A retired slot points to the fallback until it is reused.

The GPU cannot detect an old index whose slot was reused. Data that stores an index must not outlive its resource. The RHI also cannot see which bindless textures a draw reads, so passes must [declare their accesses](#barriers).

### Descriptor sets

`bind_resources(set, bindings)` fills set 1 or 2. A buffer binding can cover a range that starts at a multiple of 256 bytes, which suits every supported GPU. The backend takes a temporary set from a pool that is reset with the frame. There are no set objects to create, update or destroy. The [shader layout](#shaders-and-pipelines) defines the expected bindings, and a mismatch is fatal in Debug and Development.

Bind sets once per pass. Never bind them for each object, because the cost would grow with the scene. A set stays bound while later pipelines of the same kind declare the same bindings in it and in all lower sets. Passes with several pipelines therefore keep one layout. Set root constants again after binding another pipeline.

### Constants

A draw or dispatch receives up to 128 bytes of root constants, usually indices and counts. Larger data, such as camera and pass settings, comes from ordinary buffers. There is no separate constant buffer type. Add one only if measurements justify it.

## Shaders and pipelines

`ShaderDesc` contains the stage, entry point, compiled code and a `ShaderLayout`. The layout lists the bindings of sets 1 and 2, the size of root constants and the compute group size. The offline compiler produces it, so the runtime needs no reflection. The Vulkan backend accepts SPIR-V.

| Descriptor | Contents |
| --- | --- |
| `GraphicsPipelineDesc` | Vertex or mesh shader, optional pixel shader, color and depth formats, blending, topology, fill mode, culling, depth bias, depth and stencil state |
| `ComputePipelineDesc` | One compute shader |

**Mesh shaders** replace the vertex shader and generate their own primitives, so topology and the index buffer do not apply. They read geometry through sets like vertex shaders. Task shaders are not supported.

**Only the viewport and scissor rectangle are set while recording.** Everything else is part of the pipeline.

- Creating a pipeline compiles driver code and can take many milliseconds. Do it during loading or in [background tasks](jobs.md#background-tasks), never at the first draw.
- The RHI creates what it is asked for. `render` decides which variants exist and avoids duplicates.
- The driver's pipeline cache is exposed as bytes. The application loads it before `initialize` and saves it through [IO](io.md) after the [pipelines of the game](render-materials.md#pipelines-at-the-start-of-the-game) were created. The driver validates it, and invalid data is ignored.

Viewports, winding and depth follow the [math conventions](math.md#conventions). The backend hides the Vulkan differences.

## Recording commands

```cpp
rhi::CommandBuffer& cmd = m_device.acquire_command_buffer(rhi::QueueType::Graphics, context.get_worker_index());

cmd.begin_region("tonemap");
cmd.barrier(barriers);
cmd.begin_rendering(rendering_desc);
cmd.set_viewport(viewport);
cmd.set_scissor(scissor);
cmd.bind_pipeline(m_tonemap_pipeline);
cmd.bind_resources(1, bindings);
cmd.set_root_constants(constants);
cmd.draw(3);
cmd.end_rendering();
cmd.end_region();
cmd.close();
```

| Group | Commands |
| --- | --- |
| Rendering | `begin_rendering`, `end_rendering` with load and store operations per target |
| State | `bind_pipeline`, `bind_resources`, `set_root_constants`, `set_viewport`, `set_scissor`, `bind_index_buffer` |
| Drawing | `draw`, `draw_indexed`, `draw_mesh` and their indirect forms, with an optional GPU-written count |
| Compute | `dispatch`, `dispatch_indirect` |
| Transfer | Copies between buffers and textures, `fill_buffer` |
| Other | `barrier`, `begin_region`, `end_region` |

- One thread records a command buffer. Different jobs record different ones in parallel. Each pass is recorded by one job.
- Native pools exist per recording slot, frame and queue type, so recording takes no locks. The caller passes its slot, normally the worker index, because `rhi` does not know `jobs`.
- Close every command buffer and submit or discard it before its frame ends.

## Barriers

Barriers are fully explicit. The RHI never tracks or guesses the state of a resource. `rdg` tracks states and generates the barriers of its passes. Code outside RDG writes them by hand.

A barrier names the resource, an optional range and its `before` and `after` states. With `discard`, it drops the old contents but still waits for the accesses in `before`. Discarding cannot be combined with a change of the queue type.

| `ResourceState` | Access |
| --- | --- |
| `Undefined` | A new texture without earlier access. Only valid as `before`. Discards the contents and waits for nothing |
| `CopySource`, `CopyDestination` | Transfer commands |
| `ShaderRead`, `ShaderWrite` | Shader access in the given stages |
| `RenderTarget`, `DepthWrite`, `DepthRead` | Attachments |
| `IndexBuffer`, `IndirectArguments` | Fixed-function reads |
| `Present` | Handover to the swapchain |

- Read states can be combined. A write state stands alone.
- A barrier from `ShaderWrite` to `ShaderWrite` orders two writing passes.
- Pass several barriers in one call so the backend can batch them.
- Moving a resource between queue types needs matching barriers on both queues that name the source and destination queue.

In Debug and Development, enable Vulkan synchronization validation to find missing barriers. It has limited insight into bindless access, so RDG declarations must be complete.

## Submission and frames

| Queue | Fallback | Use |
| --- | --- | --- |
| `Graphics` | — | Rendering, compute and copies |
| `Compute` | `Graphics` | Asynchronous compute, after M05 |
| `Transfer` | `Graphics` | Uploads |

`submit(desc)` takes a queue, command buffers in execution order, points to wait for and any swapchains it renders to. The given order applies regardless of which job finished recording first. It returns a `SubmitPoint`, which is a queue and a timeline value. `is_complete(point)` checks it without blocking, and another submission can wait for it.

```mermaid
flowchart LR
    Begin[begin_frame · main thread] --> Acquire[Acquire swapchain images · main thread]
    Acquire --> Record[Record · parallel jobs]
    Record --> Submit[Submit and present · one job]
    Submit --> End[end_frame · main thread]
```

- `begin_frame` waits until the GPU has finished the oldest frame, then recycles its memory, command pools and destroyed resources. It runs on the main thread before the [job graph](jobs.md#rules-for-job-code) starts, because jobs never wait for the GPU.
- Two frames are in flight by default, configurable from one to three. Three can smooth frame times but add latency and memory.
- Tools and headless programs use the same frame calls around each batch of work.
- `notify(point, queue, user_data)` publishes a [completion](core.md#completion-queues) once the GPU reaches the point. `begin_frame` publishes them. Use it for readback.
- `wait_idle()` waits for all submitted work outside a frame and publishes every notification. Consumers use it to drain their queues before shutdown.

**Frame data.** `allocate_frame_data(size, alignment)` returns mapped memory together with its buffer handle and offset, ready to bind as a range. Use it for data written every frame, such as cameras, pass settings and [scene updates](render-geometry.md#uploads). The memory is valid until the end of the frame's GPU work. The capacity is 16 MiB per frame by default. A full buffer returns `OutOfCapacity`.

## Uploads

`Uploader` fills new `GpuOnly` resources without blocking. It uses only the public device API, so every backend shares it. Its staging budget is 64 MiB by default.

1. **Reserve.** `reserve(size)` returns a mapped staging block from any thread, or `OutOfCapacity` when staging is full. The caller retries later or splits the data, for example by mip.
2. **Write.** Fill the block from a background task or read an uncompressed file into it directly.
3. **Submit.** `submit(desc)` queues copies into a buffer or texture with a final state and a completion queue. Keep the destination alive until its completion. `cancel(block)` returns an unused block.
4. **Copy.** `flush(recording_slot)` records everything queued into one command buffer on the transfer queue. It runs once per frame on the submitting thread.
5. **Publish.** `publish(cmd)` runs at the start of each frame. It hands finished resources over to the graphics queue and publishes their completions. Submit this command buffer before any that uses these resources.

A texture upload fills whole mips from tightly packed data. `cancel_all(queue)` completes the remaining uploads of one completion queue with `Cancelled`, so its owner can shut down.

**Decompress elsewhere first.** Staging memory is slow to read, and [decompression reads its own output](compression.md). Decompress into ordinary memory, then copy into staging.

Change resources that are already in use through frame data and copies or compute shaders on the graphics queue instead.

## Presentation

`SurfaceDesc` contains a window system kind, a display pointer and a 64-bit window value. The application fills it from Platform's `NativeWindow`. Neither `rhi` nor the Vulkan plugin depends on Platform.

- Each window has one swapchain. Create, acquire, resize and destroy it on the main thread. Destroy it before its window. Destruction waits until the GPU no longer uses it.
- `acquire(swapchain)` returns a texture and a status. For `Outdated`, call `resize` and skip this window for one frame. `Suboptimal` images remain usable. Skip minimized windows without acquiring.
- The swapchain never resizes itself.
- If a submission fails without a device loss, skip `present`. The next `acquire` returns `Outdated`, and `resize` frees the unused image. A lost window surface is reported the same way, and `resize` recreates it.
- `present(swapchains)` runs on the submitting thread after the last submission that renders to them.
- Present modes are `VSync` (default), `LowLatency` and `Immediate`. An unsupported mode falls back to `VSync`. Output is SDR with sRGB encoding. Defer HDR displays.

Offscreen rendering uses the normal device without a swapchain. `DeviceDesc` states whether presentation is needed, so such programs run without a display.

## Device loss

A driver crash, a driver update or a removed GPU can end the native device at any time. The engine does not recover from it. The application saves critical data and exits in the normal order.

1. **Detect.** The operation that notices the loss returns `DeviceLost`. The device logs one report with the reason, and `is_lost()` stays true.
2. **Finish the frame.** From then on, `submit`, `acquire`, `present` and every creation return `DeviceLost`. Waits end at once, recording has no effect and pending completions arrive with `DeviceLost`. Nothing crashes, so the running jobs can complete.
3. **Notify.** The application checks `is_lost()` after each frame and stops scheduling frames. It then calls its [save function](app.md#serious-errors) on the main thread to store critical data such as progress or open documents. **This function must not call the RHI.** Worlds and other CPU data are intact.
4. **Exit.** The application shuts down in the normal order and returns exit code 1. Destroying resources and shutting down the device work as usual after a loss.

The device offers no callback, because a loss can surface on any thread in the middle of a job. The application treats it like any other [serious error](app.md#serious-errors). The null device can simulate a loss to exercise this path.

## Diagnostics

- **Validation.** Enable the Vulkan validation layers by default in Debug and optionally in Development. Send their messages to the engine log. A missing layer causes a warning. Layers older than 1.3.226 do not know mesh shaders and report false errors, so the device turns mesh shaders off while such a layer is active. They also compare pipelines of different render passes. They assume that a draw reads every bindless texture, which makes synchronization checks of sampled textures useless. The device hides these messages, so update the layer to see real problems of this kind.
- **Regions.** `begin_region` marks commands for RenderDoc and Nsight. The scoped macro `WG_RHI_REGION` wraps it.

**Null device.** `register_null_device` provides a `Device` without a GPU. It checks handles, descriptors and recording order, and completes all submitted work immediately. It produces no images. Use it for headless programs, tools and tests of code that needs a device.

### Profiling and statistics

**Every backend must provide both.** They follow the [profiling configuration](core.md#profiling) and the [statistics switch](../engineering.md#performance-measurement-and-validation).

| Kind | Content |
| --- | --- |
| CPU scopes | Beginning and ending a frame, waiting for the GPU, submission, presentation, pipeline creation and uploads |
| GPU time | One Tracy zone per region, measured with timestamps. The null device has none |
| `Device::get_region_times()` | GPU time of each region in the last completed frame, for the [debug UI](render-deferred.md#debug-tools). Only in Debug and Development |
| `Device::get_stats()` | Last completed frame: memory per kind, used bindless slots, frame data, submissions, command buffers, draws, dispatches, copies, barriers and set bindings |
| `Uploader::get_stats()` | Staging memory in use, reserved blocks and bytes uploaded so far |

- An indirect call counts as one draw or dispatch, because only the GPU knows the real number.
- Command buffers count their own commands and `submit` adds them up, so parallel recording shares no counters.
- Backends pass their numbers to `report_stats` once per frame. It draws the same plots for every backend. The uploader reports in `flush`.
- `backend::GpuProfiler` tracks regions and sends the zones for every backend. A backend only writes and reads timestamps.
- Without statistics the counters are compiled out and `get_stats` returns zeros. `get_memory_stats` works in every build, because streaming depends on it.

## Threading

| Operation | Rule |
| --- | --- |
| Create, destroy and `get_shader_index` | Any thread. Short internal locks |
| Pipeline creation | Any thread. Slow |
| `acquire_command_buffer` | Any thread, one at a time per recording slot |
| `get_stats`, `get_memory_stats` | Any thread. Short internal locks |
| `allocate_frame_data`, `is_lost` | Any thread, during a frame for `allocate_frame_data` |
| `CommandBuffer` | One thread at a time |
| `submit`, `present`, `Uploader::flush` | One thread at a time |
| `Uploader::reserve`, `submit`, `cancel` | Any thread |
| `begin_frame`, `end_frame`, `wait_idle`, swapchains | Main thread |

## Implementation and lifetime

**Shared backend code.** Public headers under `include/wmoge/rhi/backend/`, in namespace `wmoge::rhi::backend`, contain what every backend needs: command checks with statistics, pipeline layouts, bindless index tables, debug names and GPU profiling. Only backends include them. Resources live in the [bounded pools](core.md#handles-and-typed-pools) of Core. Private files and types of a backend carry its name as a prefix, such as `vulkan_context.cpp` and `VulkanContext`.

The Vulkan plugin loads all functions through `volk`. Vulkan-Headers are vendored beside it at the matching version, so building needs no Vulkan SDK. Only the plugin includes them. The Vulkan loader comes from the system, and its absence is an ordinary initialization failure.

`Device::initialize` selects the GPU and allocates pools, tables, frame memory and command pools. Recording and submission then allocate nothing from the engine heap. Drivers may request a few bytes inside a call, which the Vulkan backend serves from fixed slots. Resource creation may allocate inside the driver, so keep it out of steady frames.

Consumers shut down first, following [DI order](di.md#lifecycle). `shutdown` waits for the GPU, releases retired resources and reports remaining ones as leaks by name.

| Failure | Result |
| --- | --- |
| GPU memory or budget exhausted | `OutOfMemory` |
| Pool, table, staging or frame data full | `OutOfCapacity` |
| No suitable GPU or unsupported format | `Unsupported` |
| Device lost | `DeviceLost` |
| Other native failure | `SystemError`, logged once with the native code |

Stale handles are fatal in every build. Invalid descriptors return `InvalidArgument` in every build and log the reason. Exceeding the command buffers per recording slot and frame is fatal, because it has a known upper bound. Check other misuse, such as wrong recording order or mismatched bindings, in Debug and Development.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Vulkan 1.3 without fallback | One modern code path with simple synchronization and rendering. Older GPUs are excluded | Vulkan 1.4 guarantees more but runs on fewer systems. Supporting 1.2 adds a second path |
| Virtual `Device` and `CommandBuffer` | Plugins, DLLs and a null device share one contract. Each command costs a virtual call, which matters little with GPU-driven drawing | Compile-time selection is slightly faster but binds the engine to one backend |
| Bindless textures, everything else in sets | Materials need no binding per object, and writes stay visible in one place. Shared data must live in a few large buffers | Bindless buffers allow many separate buffers but add a second access path. Writable bindless textures are hard to check. Sets everywhere prevent shared indirect draws |
| No raw GPU pointers | Buffers are bound with a known range and map to DirectX 12 | Pointers are natural in shaders, but mistakes often lose the device and HLSL for DirectX 12 has no equivalent |
| Optional mesh shaders without task shaders | Geometry can be drawn in small clusters, and GPUs without support still run the engine. `render` needs a vertex path as well | Requiring them excludes older GPUs. Task shaders add a stage that compute culling with indirect draws can replace |
| Temporary descriptor sets | No objects to manage or update while in use. Written again every frame | Persistent sets save writes but need lifetime rules |
| Shaders fetch vertices | No vertex layouts in pipelines, and different meshes share a draw. Shaders must unpack data | Fixed vertex input is familiar but multiplies pipelines |
| Explicit barriers, tracked by RDG | One owner of state with full knowledge of passes. Manual code must be correct | Tracking in the RHI cannot see bindless use and conflicts with parallel recording |
| Complete pipeline state, dynamic viewport and scissor only | Pipelines are predictable, can be compiled ahead and map to every API. More variants exist | Dynamic culling and depth state reduce variants but hide part of the state in command order |
| Command buffers end with their frame | Simple recycling and destruction. Long background recording is impossible | Independent lifetimes need tracking per command buffer |
| Save and exit after device loss | Critical data survives and no system needs code to rebuild GPU resources. The user must restart | Recovery keeps the application open, but every owner of GPU resources must release and recreate them at runtime. Ending at once loses work |
| `Uploader` in `rhi` | Samples, tools and `render` share one implementation | In `render`, simple programs could not upload |
| One GPU budget | Enough to protect the system and trigger eviction. Cannot stop one category from using it all | Limits per category follow once real use is known |
| `SurfaceDesc` in `rhi` | No dependency on Platform. The application copies three values | A Platform dependency saves the copy but couples each backend to it |
| Vendored Vulkan-Headers | Builds without an SDK at a known version. One more dependency | The SDK must be installed on every machine |

## References

- [Vulkan specification](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html)
- [volk](https://github.com/zeux/volk)
- [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers)
- [Vulkan Memory Allocator](https://gpuopen-librariesandsdks.github.io/VulkanMemoryAllocator/html/)
