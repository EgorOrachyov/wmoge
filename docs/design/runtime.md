# Runtime

[Architecture](../architecture.md#runtime-pipeline) · [Jobs](jobs.md#job-graphs) · [ECS](ecs.md#order) · [World](world.md#worlds) · [Simulation](simulation.md) · [Render](render.md#frame) · [App](app.md#frame-loop)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`runtime` decides **when** something runs: the jobs of a frame, the systems of each world and the steps of time. It is an L4 runtime module under `engine/runtime/runtime/` with the namespace `wmoge::runtime`. It depends on `core`, `di`, `platform`, `io`, `debug_draw`, `debug_ui`, `jobs`, `asset`, `schema`, `serialization`, `config`, `ecs` and `world`.

| Concern | Owner |
| --- | --- |
| **What** runs in a world: built-in components and systems | [`simulation`](simulation.md) |
| Workers, execution of graphs | [`jobs`](jobs.md) |
| Entities, order and access of systems | [`ecs`](ecs.md) |
| Worlds, clocks, regions | [`world`](world.md) |
| Main loop, window events | [`app`](app.md) and the program |

`runtime` knows no meshes, physics, sounds or windows. It can therefore be tested with a few simple systems.

## API

```cpp
// Once, in Application::start
WG_TRY(m_runtime.start(services));
const Result<world::WorldHandle> world = m_runtime.create_world("game"_sid, {.scene = hospital});
WG_TRY(world.status());

// Every frame, on the main thread
WG_TRY(m_runtime.execute_frame(time.elapsed));
```

| Function of the service `Runtime` | Effect |
| --- | --- |
| `start(services)` | Reads the [files](#files), freezes the registries of systems and frame jobs and builds all graphs. Systems receive the services |
| `create_world(kind, desc)` | Finds the [lists](#system-lists) of this kind, creates the world through [`WorldManager`](world.md#worlds) and prepares its job graphs |
| `destroy_world(world)` | Releases the job graphs, then the world |
| `set_active(world, is_active)` | An inactive world, such as a hidden preview, costs almost nothing. Only a few systems of `frame` run to [report removed objects](simulation.md#collecting-for-rendering). Its time stands still |
| `execute_frame(time)` | Runs the frame graph. Returns when simulation and rendering are finished |
| `get_job_stats(name)` | Timings of a job in the last frame |

- Call all of them on the main thread between frames.
- **The program calls `start`, not DI**, because every service must have registered its systems and jobs before. No service receives the [container](di.md), so `start` passes it on.
- The program names its frame file and the kinds of worlds it needs at startup. Others are not loaded, so a headless server needs no rendering systems.
- Tests and small tools can run a world [without a frame graph](jobs.md#world-graphs) or [without jobs](ecs.md#order).

## Frame

**Simulation fills a packet, and rendering draws it in the next frame, while simulation already works on the following one.**

```mermaid
flowchart LR
    Begin[begin_frame] --> Swap[render_begin] --> Worlds[update_worlds] --> Assets[update_assets]
    Assets --> Logic[simulate_logic] --> Ticks[simulate_ticks] --> Frame[simulate_frame] --> UI[update_ui] --> Extract[extract_ui] --> End[end_frame]
    Assets --> Apply[render_apply] --> Prepare[render_prepare] --> Build[render_build] --> Record[render_record] --> Submit[render_submit] --> End
```

If each branch takes 10 ms, the frame takes about 10 ms instead of 20, provided that enough workers are free. Both branches belong to one job graph, so there is no render thread.

| Job | Type | Work |
| --- | --- | --- |
| `begin_frame` | Main thread | Reset frame scratch, update the [debug UI](debug-ui.md#frame), calculate the steps of each world |
| `render_begin` | Main thread | Swap [packets](#shared-data), let [streaming](render-lod.md#streaming) request assets. Separate because `runtime` does not know `render` |
| `update_worlds` | Main thread | [`WorldManager::update`](world.md#worlds): add and remove regions |
| `update_assets` | Main thread | [`AssetSystem::update`](asset.md#loading): publish and release assets |
| `simulate_logic`, `simulate_ticks`, `simulate_frame` | Subgraph | Run the [lists](#system-lists) of all active worlds |
| `update_ui` | Single | [Update screens](ui.md#order) after simulation: commands, their scripts, changed values, animations and layout. Scripts of screens can use worlds here, because no system runs |
| `extract_ui` | Single | Write each context’s back packet using the current frame’s copied anchors |
| `update_saves` | Main thread | [Start waiting saves](save.md#saving) and collect results |
| `capture_save` | Parallel | [Copy saved state](save.md#saving) after simulation and `update_ui`, which can still change worlds. Skipped without a request |
| `render_*` | | See [render](render.md#frame) |
| `end_frame` | Main thread | Collect statistics |

UI-enabled profiles run both UI jobs even when the world lists are empty. Headless profiles omit them. Input routing and consumption happen [before the graph](input.md#frame). Rendering reads only the previous packets.

Engine modules add their jobs to the service [`jobs::JobRegistry`](jobs.md#registration-and-profiles) while they are initialized.

The jobs before the branches do not run in parallel with anything, so **they must stay short**. World and asset updates therefore have budgets per frame.

Waiting for the GPU happens [before the graph](rhi.md#submission-and-frames), because jobs never wait for it.

### Shared data

The branches run at the same time and must not share data that changes.

| Data | Rule |
| --- | --- |
| Scene packet | Two per render scene. Simulation writes one while rendering reads the other. `render_begin` swaps them |
| [UI packet](ui.md#packet-ownership) | Two per UI context. Publish at `render_begin` even when no world is active. The UI producer and rendering workers use opposite packets |
| Packet memory | Scene packets take pages from [one pool](render.md#scene-and-frame-packet), and each UI context alternates its own arenas. Keep data alive through the last reader and upload copy |
| Components and world data | Rendering never reads them. Everything it needs, including cameras and [debug draw](debug-draw.md#into-the-frame-packet), is in the packet |
| [Live settings and tweakables](debug-ui.md#values-that-can-change) | Change only in `begin_frame` or between frames. Background tasks use copies |
| Assets | Change only in `update_assets` |
| Released assets | **Removed at the earliest two updates after their release.** Until then, a waiting packet can still use them |
| Render handles | Simulation reserves and releases them. A handle is reused only after its removal was applied |
| Results of rendering, such as VFX events | Published by `begin_frame`, so systems see them in a later frame |

A world is destroyed between frames. Discard its pending scene packet and detach its UI bindings. Surviving UI contexts continue to publish screen content during the transition.

### Window

`render::FrameRenderer` owns the rendering jobs for one window. The application calls it around the graph:

```cpp
WG_TRY(renderer.begin_frame(width, height)); // Waits for the GPU and takes an image of the window
WG_TRY(runtime.execute_frame(real_time));
WG_TRY(renderer.end_frame());                // Returns the first error of the jobs
```

A size of zero stands for a minimized window. Packets are then still applied, so no change is lost, but nothing is drawn. `frame/frame.yaml` contains both branches, `frame/frame_headless.yaml` only simulation.

### Delay

Drawing one frame later adds about 17 ms at 60 FPS and 33 ms at 30 FPS. This also affects the camera. Measure it in the first playable scene. If looking around feels slow, rendering can take the newest rotation of the camera just before drawing.

## System lists

A world has three lists. Each runs its systems [in order](ecs.md#order).

| List | Runs | Step | Contents |
| --- | --- | --- | --- |
| `logic` | Once per frame | Frame time | Input, scripts, enemies, doors, timers, animation states |
| `tick` | 0 to 4 times per frame | Always 1/60 s | Physics and what must stay stable, such as forces |
| `frame` | Once per frame, also while paused | Frame time | Camera, interpolation, bones, audio, collecting for rendering |

**Put a system into `logic` by default.** Use `tick` only if the size of the step changes the result noticeably. Expensive decisions can run less often, for example every fifth frame.

Before each run of a list, the shapes of its previous run are removed from [debug draw](debug-draw.md#lifetime).

Worlds run in parallel. All worlds finish one list before the next one begins.

### Kinds of worlds

| Kind | `logic` | `tick` | `frame` |
| --- | --- | --- | --- |
| Game | Everything | Everything | Everything |
| Edit | None | None | Positions of children, collecting for rendering |
| Preview | Optional, for example animation | None | Collecting for rendering |
| Headless | Everything | Everything | No audio or rendering |

These are only different lists. The code has no special cases. Playing in the editor creates a separate game world, and the edit world is inactive meanwhile.

## Files

| File | Contents |
| --- | --- |
| `frame/frame.yaml` | Jobs of the frame. Programs can name another file, such as `frame/frame_headless.yaml` |
| `frame/worlds/game.yaml` | The three lists of one kind of world, which has the name of the file |
| `frame/groups/transforms.yaml` | One [system group](#system-groups) |

```yaml
# frame/frame.yaml, shortened
graph: frame
jobs:
  - name: begin_frame
  - { name: render_begin,   after: [begin_frame] }
  - { name: update_worlds,  after: [render_begin] }
  - { name: update_assets,  after: [update_worlds] }
  - { name: simulate_logic, after: [update_assets] }
  - { name: simulate_ticks, after: [simulate_logic] }
  - { name: simulate_frame, after: [simulate_ticks] }
  - { name: update_ui,      after: [simulate_frame] }
  - { name: extract_ui,     after: [update_ui] }
  - { name: render_apply,   after: [update_assets] }
  - { name: render_prepare, after: [render_apply] }
  - { name: render_build,   after: [render_prepare] }
  - { name: render_record,  after: [render_build] }
  - { name: render_submit,  after: [render_record] }
  - { name: end_frame,      after: [extract_ui, render_submit] }
```

- The engine supplies all standard files. **A project file with the same path replaces the engine file completely.** Files are never merged.
- An entry of a job can override `grain` and `priority`, an entry of a system `parallel` and `grain`. An entry without options is only a name.
- Changes need a restart, not a rebuild.
- The runtime [has no YAML parser](app.md#project). The executable supplies the loader, as for the project: `project::YamlRuntimeLoader` reads YAML, and Shipping uses `CookedRuntimeLoader`. `runtime` owns the schemas.
- `wmoge_project_cooker` writes all frames and kinds of worlds of a project to one [cooked file](serialization.md#cooked-files), `runtime.wgcooked`, with all groups already replaced.
- The engine files are in `engine/frame/`. The build copies them to `frame/` beside the executables.

### System groups

**A group is a named part of a list**, so a game does not repeat every engine system:

```yaml
# frame/groups/transforms.yaml
group: wmoge.transforms
systems:
  - destroy_orphans
  - sync
  - update_transforms
```

```yaml
# frame/worlds/game.yaml, shortened
world: game
logic:
  - group: wmoge.begin_logic
  - enemy_think
  - sync
  - group: wmoge.transforms
```

- Loading replaces the entry with the systems of the group. Nothing else in the engine knows groups.
- Plugins can supply groups under their own name, such as `encounters.spawning`, [beside their libraries](plugin.md#libraries). They [cannot add frame jobs](jobs.md#registration-and-profiles).
- A group cannot contain another group.
- A game can write out the systems instead, if it needs another order.
- Development builds can log the final lists with `RuntimeDesc::log_lists`.

`simulation` describes the [standard groups](simulation.md#order-of-a-frame).

## Time

`begin_frame` calculates the steps of each world:

1. Multiply the real frame time by the speed of the world. A paused world gets zero.
2. Limit the result to the length of `max_ticks_per_frame` ticks. This is the step of `logic`.
3. Add it to the time that earlier ticks left over, and run one tick for every full tick length.
4. The rest, as a fraction of a tick, serves [interpolation](simulation.md#positions-for-drawing).

| Frame rate | Ticks per frame |
| --- | --- |
| 144 FPS | 0 or 1 |
| 60 FPS | Usually 1 |
| 30 FPS | 2 |

- Limiting both together keeps logic and physics in step. After a long stall, the game continues without catching up. Below 15 FPS it runs slower than real time, which is not a supported case.
- **Loading:** until the scene is [ready](world.md#worlds), a world behaves as if paused. Otherwise objects would fall through a floor that is still missing. The same applies if loading failed.
- **Paused:** `logic` and `tick` do not run. `frame` still does, so the image, menus and the editor keep working.
- Systems of a list read their step from the [context](ecs.md#systems). The world data `WorldTime` also contains the time since the start of the world, the real frame time and the fraction of a tick. The camera of the editor uses real time.

### Settings

```text
# config/game.cfg
simulation.tick_rate = 60
simulation.max_ticks_per_frame = 4
```

Both belong to the project, not to the player.

## Failures

| Problem | Result |
| --- | --- |
| Unknown job, system or group, wrong order of jobs, invalid file | Startup fails. All errors are reported together with file and name |
| Unknown kind of world | `create_world` returns `NotFound` |
| Scene cannot be loaded | The world becomes [`Failed`](world.md#worlds), and the program decides what to show |
| Device lost | The jobs of the frame complete. The program [checks the device](app.md#frame-loop) after `execute_frame` and exits with code 1 |
| Frame longer than the limit | The remaining time is dropped and counted in the profiler |

## Memory and threading

- Graphs are compiled at startup and shared by all worlds of a kind. Each world has its own instances.
- A steady frame allocates nothing from the heap.
- The main thread runs its own jobs and waits for the rest of the graph.

## Delivery

| Milestone | Contents |
| --- | --- |
| M07 | `logic` list in `ecs` and `WorldGraph`, files and groups, frame graph with the simulation branch, time, several worlds, update of the debug UI |
| M08 | Rendering branch, two packets, delayed removal of assets |

`runtime::register_debug_ui` adds the panels of settings, frame times, jobs, memory and worlds. The engine supplies `frame/frame_headless.yaml`. It does not contain the jobs of [`save`](save.md), because not every program saves. `frame/frame.yaml` follows with the rendering branch. Groups and kinds of worlds belong to [`simulation`](simulation.md).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Rendering parallel to the next simulation | Both can use nearly the whole frame, which 60 FPS needs. Adds one frame of delay and a second packet | One after the other has less delay but adds up both times. A render thread needs its own scheduling and gains nothing over jobs |
| Worlds and assets change only before both branches | No locks and simple lifetimes. This part is not parallel and must stay short | Updates during the frame need protection in every reader |
| Logic once per frame, only physics in ticks | Input is seen exactly once, scripts and enemies run once, and physics stays stable. Logic depends slightly on the frame rate | Everything in ticks repeats expensive logic at 30 FPS and complicates input. Everything with a variable step makes physics unstable |
| Exact repetition is not a goal | Allows variable steps and [messages without order](ecs.md#messages). Excludes [some kinds of multiplayer](simulation.md#multiplayer-and-replays) | Fixed logic steps and sorted messages cost time in every frame |
| Limit of 4 ticks | A slow frame cannot cause an even slower one | Catching up fully can end in a standstill |
| Groups as parts of files | Short lists for games without a new concept in the code | Hidden engine systems are shorter still, but the order is not visible |
| Project files replace whole files | The final file is always visible in one place. The project must adopt engine changes by hand | Merging lists needs rules for inserting, moving and removing entries |
