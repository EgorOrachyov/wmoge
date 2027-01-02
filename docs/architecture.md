# WMOGE architecture

[Engineering handbook](engineering.md) · [C++ contracts](coding-style.md) · [Project goals](../README.md)

These decisions define the overall architecture and pipelines for the rewrite. Detailed subsystem designs still require approval.

[Folders](#repository-layout) · [Layers](#runtime-layers) · [Linkage](#modules-and-linkage) · [Composition](#application-composition) · [Lifecycle](#lifecycle) · [Worlds](#worlds-and-scenes) · [Execution](#execution-and-synchronization) · [Frame](#runtime-pipeline) · [Rendering](#rendering-pipeline) · [Handles](#handles-and-pools) · [Schemas](#schemas-and-generated-data) · [Content](#content-pipeline)

## Product structure

| Part | Responsibility |
| --- | --- |
| Runtime engine | Reusable C++ technology in L0–L4, from allocation to world streaming, simulation and rendering. |
| Game framework | C++ gameplay plugins for interaction, inventory, combat, AI, quests or traffic. Share reusable plugins in WMOGE and keep game-specific ones in the game repository. Both follow the [runtime contract](engineering.md#runtime-contract). |
| Game project | Designer-authored scenes, assets, materials, shaders, cinematics, scripts and script data. Contains nothing that needs C++ compilation. A prebuilt launcher and selected plugins can run a content-only game without CMake or a game class. |

**Only compiled code adds [schemas](design/schema.md).** A game that needs its own types adds a plugin or native game module. Players can extend a game with [user packages](#user-packages), which contain assets only.

Expose declared plugin components, properties and functions to editors and scripts through explicit, preferably generated bindings. Keep intensive work in C++. Native games can omit scripting.

The own [script language](design/scripting.md) compiles to bytecode offline. Share code and constants between all instances of a script. Isolate each script's execution state logically in bounded, automatically managed storage. Share VM infrastructure and pool instance state to avoid a heavyweight allocation per script. Scripts consist of states and sequences that can wait for time, events and native actions. Validate scripts, provide development debugging and prevent unsafe native access. Errors and exhausted budgets stop only the affected script. Calls on objects that no longer exist do nothing.

**Scripting owns script code and script data.** Both are files of the scripting system. Script data types are defined in the script language, not in schemas, so content-only games and user packages can add their own data without C++. Other systems see scripts and script data as ordinary assets whose content only `scripting` understands. Entities reference them through a built-in component, and a script manager holds live values. Scripts save [only marked fields and their state](design/scripting.md#saving-and-reloading). The [scripting design](design/scripting.md) defines the language, native functions, data and tools.

## Repository layout

Folders group code by ownership and where it runs. [Layers](#runtime-layers) govern module dependencies. These examples show the intended layout with selected modules and plugins. See the [engineering handbook](engineering.md#projects-and-modules) for the contents of each module.

```mermaid
flowchart LR
    Game[External game project] -->|selects| Plugins[Runtime plugins]
    Game -->|opens in| Editor
    Game -->|cooked by| Tools[Command-line tools]
    Editor --> Dev[Development modules]
    Tools --> Dev
    Dev --> Engine[Runtime engine]
    Plugins -->|implement or extend| Engine
    Launcher -->|runs| Game
    Launcher --> Engine
```

### Engine repository

```text
wmoge/
├── CMakeLists.txt                 Build the workspace and export the engine package
├── engine/
│   ├── runtime/                  core, jobs, ecs, rhi, render, world, app, ...
│   ├── dev/                      scene_tools, asset_tools, cooking, ddc, ...
│   ├── assets/                   Shared engine content
│   ├── frame/                    Standard frame, world lists and system groups
│   └── shaders/                  Engine shaders and shared CPU/GPU declarations
├── plugins/
│   ├── graphics/rhi_vulkan/      Implements the engine RHI
│   ├── gameplay/inventory/       Reusable game systems
│   ├── importers/mesh_importer/  Import support for editor and CLI
│   └── editor/ui_imgui/          Implements editor presentation contracts
├── editor/                       editor_api, editor_ui and editor host
├── tools/                        Headless compilers and content CLI
├── launcher/                     Generic game executable
├── samples/                      Runnable projects for validation
└── templates/                    Starting points for separate game repositories
```

The editor and command-line tools share `engine/dev/` so both can cook the same scene without opening an editor window. The editor also hosts runtime worlds for preview and play. The launcher uses runtime modules and selected runtime plugins. Editor UI, importers and cooking code stay out of retail builds.

### Separate game repository

```text
night_shift/
├── night_shift.wgame             Project descriptor and plugin selection
├── config/                       Game settings
├── frame/                        World lists, optional frame and system groups
├── input/                        Actions and layouts of keys
├── sources/                      Original meshes, textures and audio
├── assets/                       Scene folders, shared prefabs, materials and scripts
├── shaders/                      Game-specific shaders
├── CMakeLists.txt                Optional native build against installed WMOGE
├── plugins/gameplay/encounters/  Optional game-specific extension
│   ├── encounters.wgplugin       Identity, modules and dependencies
│   ├── runtime/                  Encounter components and systems
│   └── dev/                      Optional encounter authoring tools
└── .wmoge/                       Local cache and cooked outputs, ignored by Git
```

1. **Select.** A content-only game uses the prebuilt launcher and plugins, such as inventory. It can omit CMake and local plugins entirely.
2. **Extend.** For native encounters, the game's [CMake project](development.md#workspace-and-external-games) finds the installed engine and links `wmoge::engine`. Declare any inventory API dependency in both the plugin descriptor and CMake. The engine repository remains independent of the game.
3. **Author and cook.** Open the same `.wgame` in the editor or process it with the CLI. Load the selected extensions, resolve their content namespaces and [cook](#content-pipeline) the game and its dependencies.
4. **Run.** The launcher uses the cooked project descriptor, asset manifest and packages. Link or load the selected runtime plugins and their dependencies according to the [build profile](#modules-and-linkage).

## Runtime layers

```mermaid
flowchart TD
    L5[L5 Applications and gameplay] --> L4[L4 Runtime]
    L4 --> L3[L3 Engine systems]
    L3 --> L2[L2 Data and resources]
    L2 --> L1[L1 Platform and execution]
    L1 --> L0[L0 Foundation]
```

Arrows show permitted dependency direction. The table lists **allowed direct CMake dependencies**. Declare only those used, with explicit public or private visibility. Layers may be skipped. Justify same-layer edges and keep them acyclic. Development modules may depend on runtime modules. Reject the reverse, upward edges, cycles and engine dependencies on concrete plugins at CMake configure time.

Allow `di` only in the [service declaration and registration files](design/di.md#module-integration) of a module. `app` may use it throughout.

[Service dependencies](#dependencies-and-registration) determine which implementations are constructed and in what order at startup. A module can depend on an interface while the application supplies a plugin implementation without a direct build dependency between the two.

| Layer | Module | Responsibility | May depend on |
| --- | --- | --- | --- |
| L0 Foundation | [`core`](design/core.md) | [Memory](design/memory.md), containers, identity, diagnostics, profiling API, allocation-free helpers, private native primitives | — |
| L0 | [`math`](design/math.md) | Conventions, value types, geometry, color, random, SIMD | core |
| L0 | [`di`](design/di.md) | Service registration and construction | core |
| L1 Platform and execution | [`platform`](design/platform.md) | OS services, windows, raw input, timing, threads, headless support | core, di |
| L1 | [`io`](design/io.md) | Virtual filesystem and async IO on dedicated threads, independent of jobs | core, di, platform |
| L1 | [`jobs`](design/jobs.md) | Workers, scheduling and JobGraph execution | core, di, platform |
| L1 | [`compression`](design/compression.md) | Block compression through codec adapters | core, di |
| L1 | [`plugin`](design/plugin.md) | Plugin resolution, loading, compatibility checks and registration | core, di, platform |
| L1 | [`rhi`](design/rhi.md) | Device contracts, opaque handles and resource creation via `Desc` structs | core, di |
| L1 | [`debug_ui`](design/debug-ui.md) | Debug menu and tweakables. Empty in Shipping except for constants | core, math, di, platform |
| L1 | [`debug_draw`](design/debug-draw.md) | Lines, shapes and text in a world for debugging. Does nothing in Shipping | core, math |
| L2 Data and resources | [`schema`](design/schema.md) | Runtime type and layout information | core, di, math |
| L2 | [`serialization`](design/serialization.md) | Cooked files, checked byte reader and writer | core, schema |
| L2 | [`config`](design/config.md) | Typed settings from simple text files and the command line, saved player options | core, di, platform, io, schema |
| L2 | [`asset`](design/asset.md) | Manifest, packages, loading and lifetime. Consumers own concrete types and loaders | core, di, platform, debug_ui, io, jobs, compression, schema, serialization |
| L2 | [`save`](design/save.md) | Save games, autosaves and their sections | core, di, io, jobs, compression, schema, serialization, config |
| L2 | [`shader`](design/shaders.md) | Compiled shader libraries and variant selection | core, rhi |
| L2 | [`ecs`](design/ecs.md) | Registry of components, messages and systems, world definitions, entity storage | core, di |
| L3 Engine systems | [`rdg`](design/rdg.md) | Render passes and GPU resource dependencies | core, rhi |
| L3 | [`render`](design/render.md) | Renderers, render scene, textures, meshes, materials, lighting and VFX | core, di, math, io, debug_draw, debug_ui, jobs, asset, schema, shader, rhi, rdg |
| L3 | [`animation`](design/animation.md) | Skeletons, clips, state graphs, poses and IK | core, di, math, debug_draw, debug_ui, jobs, asset, schema |
| L3 | [`physics`](design/physics.md) | Bodies, characters, joints and queries. Jolt is in a plugin | core, di, math, debug_draw, debug_ui, jobs, asset, schema |
| L3 | [`audio`](design/audio.md) | Controls, sounds, music and dialogue. Mixing is in a backend plugin | core, di, math, debug_draw, debug_ui, io, jobs, asset, schema |
| L3 | [`input`](design/input.md) | Input actions, layouts and key bindings | core, di, math, platform, io, schema, serialization, config |
| L3 | [`localization`](design/localization.md) | Language selection, translation tables and message formatting | core, di, asset, config |
| L3 | [`text`](design/text.md) | Font families, shaping, measurement and glyph layout | core, di, math, asset |
| L3 | [`ui`](design/ui.md) | Retained game widgets, input routing and screen, projected and world placement | core, di, math, asset, input, localization, text |
| L3 | [`scripting`](design/scripting.md) | Script VM, messages and script data. Optional | core, di, math, debug_ui, schema, asset, save |
| L4 Runtime | [`world`](design/world.md) | Live worlds, scenes, regions, prefabs, persistent objects, `Transform` and `Parent` | core, di, math, ecs, jobs, asset, schema, serialization, save |
| L4 | [`runtime`](design/runtime.md) | Frame coordination, time and generic world execution | core, di, platform, io, debug_draw, debug_ui, jobs, asset, schema, serialization, config, ecs, world |
| L4 | [`simulation`](design/simulation.md) | Other built-in ECS components, systems, storage, transform hierarchy updates and extraction | core, di, math, debug_draw, debug_ui, input, runtime, world, ecs and participating L3 systems as needed |
| L4 | [`script_api`](design/scripting.md#native-functions) | Component and system for scripts, scripts of UI screens, and the functions that scripts can call. Optional | scripting, simulation, world, ecs and the L3 systems it offers |
| L4 | [`app`](design/app.md) | Startup, main loop, serious errors and shutdown for all programs | core, di, platform, io, plugin, schema, serialization, config |
| L5 Applications and gameplay | Selected targets | Launchers, applications, samples and gameplay extensions. No permanent engine module | Required lower modules and declared plugin APIs |

Keep all L3 systems independent of ECS. Connect animation and rendering through L4. Keep built-in integration in `simulation`, functions for scripts in `script_api`, and generic `runtime` independent of L3. Add further systems such as navigation when needed.

## Development and editor

Headless development modules serve tools and editor plugins alike. Keep editor UI dependencies out of these modules.

| Modules | Responsibility |
| --- | --- |
| `schema_tools`, `reflection`, `serialization_tools` | Compilation, rich metadata and editable formats |
| `asset_tools`, `ddc`, `cooking`, `scene_tools` | Import, derived data, target processing and editable scenes |
| `shader_tools`, `script_tools`, `project` | Shader and script compilation, project management |
| `texture_tools`, `mesh_tools`, `material_tools`, `vfx_tools` | Import and cooking of [render assets](design/render.md#scope-and-dependencies) |
| `graph` | Shared node editor model, commands, validation and serialization |

Provide standalone schema, shader and script compilers and a unified content CLI. Start with a local filesystem DDC. Allow later shared caching and separate worker processes for isolation.

Keep `editor/` small. Use `editor_api` for extensions, `editor_ui` for presentation contracts and `editor` for the host application. Put inspectors, asset browsers, scene and material editors, importers and baking extensions in plugins. Use an MVVM-style separation. Editor logic exposes data, state and commands through object-oriented presentation contracts. Only the replaceable `plugins/editor/ui_imgui/` backend uses Dear ImGui or immediate-mode calls.

## Object model

| Kind | Representation and ownership |
| --- | --- |
| Values | Small independent objects such as vectors, UUIDs and names |
| Data | Plain descriptors, components and records with explicit layouts |
| Resources | Owner-managed storage with typed, non-owning handles |
| Services | Stable application-level objects with constructor-injected dependencies |
| Interfaces | Coarse-grained backend, plugin, loader, importer and adapter contracts |

No universal object, reflection, reference-counting or serialization base, object registry, per-object metadata, mandatory name or UUID. Disable native C++ RTTI. Use C++ types and concepts for static checks, stable service IDs for composition, generated type information for data and richer metadata for editing.

## Modules and linkage

Keep [module targets](design/build-system.md#02-modules-and-validation) internal and combine runtime modules into **one engine DLL** in shared builds. External games link the public SDK targets, including `wmoge::engine` and selected plugins. Support both profiles from the start through the same public APIs. Select linkage independently of Debug, Development and Shipping. Test both profiles in CI.

| Profile | Composition |
| --- | --- |
| Static | Link the game, engine and selected plugins into a standalone executable, including for retail distribution. Tools and tests can link selected modules. |
| Shared | Combine runtime modules in `wmoge_engine.dll` and development modules in `wmoge_development.dll`. The editor executable uses `wmoge_editor.dll`. Load selected plugin DLLs and an optional game DLL. Tools and tests select required shared dependencies. |

Local C++ interfaces require matching architecture, compiler, toolchain, runtime library, engine/API versions and compatible build flags and layouts. Hide symbols by default where supported. Export deliberate interfaces per binary using `WG_ENGINE_API`, `WG_DEVELOPMENT_API`, `WG_EDITOR_API`, `WG_PLUGIN_API` and `WG_GAME_API`. These expand to nothing for static linkage. Keep required templates visible and avoid mutable global exports.

Expose WMOGE values, interfaces, handles, descriptors, views, results and approved containers. Keep native and third-party types private except approved interop. Use opaque implementations or PImpl selectively. Never transfer allocating STL ownership across DLLs, except between development and editor libraries and development plugins. Their exact [build ID](design/plugin.md#build-compatibility) ensures the same compiler and runtime library. Destroy resources in their owning implementation and free through the originating allocator. Share one infrastructure instance per intended domain.

### Plugins

The [plugin design](design/plugin.md) defines the descriptor, startup steps and lifetime behind these rules.

- Each YAML `.wgplugin` declares a unique name, version, platforms, dependencies, modules and content namespace. Default settings belong in the schemas of the plugin. Select only requested plugins and their transitive dependencies. Reject direct and indirect plugin cycles, incompatibilities and conflicting exclusive providers such as graphics backends, which DI detects as duplicate services. Allow multiple providers such as importers.
- State plugin dependencies in both CMake and `.wgplugin`. Static builds use the first through a generated table, shared builds the second. Expose plugin APIs only through these dependencies. Combine internal modules into one runtime DLL and an optional development DLL that may depend on it. Development-only plugins need no runtime payload.
- Discover a versioned descriptor via a C-linkage entry point named after the plugin or a generated static table. Validate build compatibility first. Register types, let the application read settings, then register services. Plugins have no startup or shutdown functions of their own and use DI services instead.
- Register services, types, ECS systems, world data and bindings during initialization only. Avoid static constructors. **Plugin libraries stay loaded until the process exits**, because diagnostics may refer to them. Exclude hot reload and native mods. Plugins can contribute ECS systems and [renderers](design/render.md#renderer). Only engine modules and application executables may define or change the static `JobGraph`.

## Application composition

The [application design](design/app.md) defines startup, the main loop and shutdown. Continuous and one-shot programs share them through one small `Application` interface, which the launcher, editor, tools and samples implement directly. Keep `app` independent of `runtime`. Programs that run frames compose `runtime` and call `EngineRuntime::execute_frame` in each step.

Use reusable C++ profiles with overrides. The generic launcher reads a YAML `.wgame` project descriptor through a development module and its cooked form in retail. Separate persistent editor services from project state. Changing native plugins may require a restart.

Each module owns a reusable registration routine. An application profile selects enabled modules, backend plugins, typed settings and required root services. Resolve module dependencies first, register each provider once, then build the service graph automatically. Games, editors, compilers, headless runs, samples and tests select subsets without copying registrations. Support headless profiles from day one without a window, graphics device or renderer.

```mermaid
flowchart LR
    Profile[Application profile] --> Modules[Modules and plugins]
    Modules --> Registry[ServiceRegistry]
    Registry --> Graph[Required service graph]
    Graph --> Container[ServiceContainer]
    Container --> Init[Lifecycle coordinator]
    Init --> Runtime[Runtime roots]
```

**IoC resolution ends at initialization.** Runtime systems have no container, global locator, lazy construction, registration changes or repeated lookups. Create worlds and resources through initialized managers, factories, contexts, pools and arenas. Never build another dependency container during gameplay.

### Dependencies and registration

The [DI design](design/di.md) defines the API behind these rules.

- Inject required persistent dependencies as references and optional ones as explicitly registered nullable pointers. Keep associations fixed and dependencies alive through consumer destruction. Avoid setter injection and whole-engine shortcuts. Review cohesion at four to six dependencies and reconsider responsibilities above six. Bundle only genuinely related services.
- Constructors establish basic valid state. Pass validated typed descriptors to fallible `initialize(desc)`. Use explicit typed updates for dynamic settings. Pass frame, job and scratch contexts per operation and resources by handle.
- `ServiceRegistry` holds temporary registrations. Use fluent bindings such as `registry.bind<rhi::Device>().to<VulkanDevice>().with<SystemAllocator, WindowSystem>()`. Bind concrete services, interfaces, borrowed bootstrap instances or exceptional factories. Defer named bindings. Ordinary classes need no IoC metadata or mandatory service base.
- Give registered contracts explicit stable `StringId` values across DLLs. Generate size, alignment, construction, interface conversion and destruction operations from typed registrations. Check constructor compatibility at compile time. Validate identities, duplicates, mandatory dependencies and cycles at startup. Report the failing dependency chain.
- Resolve the union of declared roots and their transitive dependencies once. Order dependencies before consumers, breaking ties by registration order. Register and resolve on one thread. Parallelize initialization only with explicit scheduling and dependency guarantees.
- `ServiceContainer` owns one instance per reachable binding at a stable address in a dedicated arena sized from the graph. External instances stay externally owned. Keep initialization and shutdown callbacks in a separate lifecycle coordinator. When unit tests are requested, test ordinary services through direct construction. Test graph ordering, missing or duplicate bindings, cycles, optional services, rollback, external ownership, sealing, alignment and leaks independently.

### Lifecycle

Start with one application-owned engine instance and multiple worlds. Initialize shared services once per engine instance. Keep the lifecycle independent of process-wide singletons so separate engine instances remain possible later.

1. **Bootstrap.** Follow the [Core lifetime rules](design/core.md#process-lifetime). Establish emergency output, system allocation, tracking, logging and command-line access before composition. Bind these as borrowed instances where needed. Limit directly bound global access to logging, assertions, profiling, memory diagnostics and crash handling. Provide fallbacks before binding and after unbinding. Create the [file system](design/io.md#failures-and-lifetime), which later steps need before DI exists.
2. **Configure and resolve.** Read the project descriptor, open the user folders and log file, and load the selected plugins. Register types of modules and plugins, apply all [settings layers](design/config.md#layers), validate budgets, then register services. Resolve them and provision storage.
3. **Construct, then initialize.** Construct every required object before initializing any. Constructors cannot assume dependencies are operational. Initialize in dependency order. Track construction, initialization attempts and completions separately.
4. **Seal and run.** Publish ready roots and freeze bindings. Release resolution metadata in Shipping except necessary lifecycle records. Development may keep a read-only graph for inspection. Prepare execution graphs, mount the selected asset source and its manifest, create initial worlds and start execution. Game, editor and tool profiles select the applicable steps.
5. **Stop and unwind.** After a [serious error](design/app.md#serious-errors) such as a lost GPU device, first let the program save critical data. Stop scheduling new work, coordinate cancellation, drain asynchronous users and retire GPU work. Destroy worlds and release their resources before shutting down services in reverse dependency order. Destroy constructed objects in reverse order. Release storage, report leaks and tear down bootstrap facilities. Plugin libraries stay loaded.

On failure, preserve the original error. Roll back individual acquisitions where practical. Include the partially initialized service in cleanup. Shut down only attempted services and destroy only constructed objects. Keep cleanup safe on partial state, with one responsible owner and harmless repeated shutdown where practical. Destructors cannot propagate errors. Unrecoverable errors trigger orderly shutdown when safe. Critical corruption uses the [emergency path](coding-style.md#errors-and-diagnostics).

## Worlds and scenes

The [world design](design/world.md) defines scenes, regions, prefabs and persistent objects behind these rules.

`WorldManager` owns multiple live worlds from day one, addressed by `WorldHandle`. Each `world::World` owns an `ecs::World` for entities and components, plus its own clock, pause state, one scene and its loaded regions. Systems keep their state in [world data](design/ecs.md#world), created with each world. Share devices, workers and assets across worlds. Support independent edit, play, preview, baking and headless worlds. Register per-world storage factories for systems and plugins at initialization. Freeze the mapping from typed tags to dense slots for constant-time access without hashing, RTTI or IoC resolution during execution.

| Form | Contract |
| --- | --- |
| Source | `scene_tools` owns `SceneDocument`. YAML `.wgscene`, `.wgregion` and `.wgprefab` assets share a flat node list with parent links. A scene is a whole level, lists its regions and is stored in [its own folder](design/world.md#scene-folder). Each node has a stable `u64` ID, unique in its file, transform and metadata for static/dynamic mobility, GI baking and editor-only use. Qualify external references by asset UUID. |
| Composition | Nodes hold components or reference prefab assets. Track nested prefab dependencies and reject cycles. Instances override [values only](design/world.md#instances-and-overrides), addressed by stable node paths, never the structure. One region is one file and loads as a unit. |
| Compiled | One compiler serves offline cooking into compressed packages and on-demand editor conversion. Flatten placed prefabs and the hierarchy of static nodes, keeping parents of moving ones. Strip editor data and the IDs of nodes that are not [persistent](design/world.md#persistent-objects). Group directly loadable component arrays by archetype with a compact component ID table mapped from stable schema IDs. Use indices and fixups without pointers or an authoring tree. |
| Live | `world` integrates compiled entities in batches. Each region is one entity group and one asset group, loaded [on request](design/world.md#loading-regions). Compile independently spawnable prefabs as assets. |

Edit mode runs transforms and rendering without simulation or game scripts. Keep undo/redo in the source document and map nodes to live entities. Write changed values and components [directly into live entities](design/ecs.md#editing) before the systems of a frame run. Recreate entities only when their prefab changes. Play compiles the current document into a separate world with full simulation.

## Execution and synchronization

The main thread owns platform events, lifecycle and frame coordination. Render each simulated frame on the CPU [in parallel to the next simulation](design/runtime.md#frame) and allow multiple GPU frames in flight. Keep three execution graphs.

| Graph | Scope and ownership |
| --- | --- |
| `JobGraph` | Engine-wide static job dependencies declared in YAML and coordinated by `runtime` through `jobs`. Only engine modules and application executables register frame jobs. |
| `WorldDefinition` | Order and data access of the systems within a world, defined by [`ecs`](design/ecs.md#order). An L4 adapter compiles it for execution by `jobs`. |
| `RenderGraph` (RDG) | Render passes and GPU resource dependencies in [`rdg`](design/rdg.md), rebuilt every frame. |

### Frame execution

Register jobs in C++ with explicit contexts. Declare the nodes and dependencies of the frame graph in [YAML files](design/runtime.md#files), which a project can replace, and cook them for Shipping. `runtime` loads the profiles. Validate, compile, preallocate and freeze topology at initialization. Support main-thread, single, parallel, subgraph and external completion nodes. Vary chunk counts using pooled storage. Skip nodes only if required outputs remain valid. Defer fibers and coroutines.

World execution can fan out over active worlds concurrently where safe, with one completion boundary per world. Plugins supply data to existing jobs, register ECS work or submit independent background work. They cannot add or change nodes of the frame graph.

### World execution

Systems are [free functions](design/ecs.md#systems), including those of plugins. Their parameters declare all access to components, world data and messages. Game YAML selects the active systems in three [ordered lists](design/ecs.md#order): `logic`, `tick` and `frame`. Systems of a list behave as if they ran in this order, and those without conflicts overlap. Share immutable definitions and keep all state in the world.

Run logic once per frame with a variable step and physics in [zero or more fixed ticks](design/runtime.md#system-lists) before extraction. At initialization, an L4 adapter compiles each world definition into a [job graph](design/jobs.md#world-graphs) with one node per system, whose chunk batches run in parallel. Each world runs its logic graph once, repeats its tick graph once per tick, then runs its frame graph once. Keep serial execution available for testing without a scheduler. Apply buffered structural changes in batches at synchronization points. Place these points explicitly in the game's YAML system order. Each has exclusive access to its world, and later systems see the changes.

### Background work

Give background work [dedicated workers with a fixed budget](design/jobs.md#workers-and-scheduling) in games, so it cannot delay frames. The editor and tools may share workers between both. Order each kind by High, Normal and Low priority and prevent starvation. Revisit the split with measurements. Budget IO bandwidth, decompression, integration and uploads. Support asynchronous IO completions and dedicated real-time audio where required. Prepare rendering and record commands in parallel jobs without a render thread.

Use typed pooled request handles until consumption or release. Check for leaks. Default to completion queues, with polling, callbacks or continuations where appropriate. Defer futures. Publish at safe points and wait for cancellation acknowledgment before reclaiming storage.

### Synchronization

- Keep dependency ordering deterministic. Independent jobs may run in any order. Enforce deterministic simulation results where required. General jobs may declare resource access for validation. ECS access declarations are mandatory.
- Document access as thread-affine, externally synchronized, concurrent read, partitioned write or internally thread-safe. Publish immutable read phases, partition writes or merge worker-local results. Batch structural mutations at synchronization points. Prefer job dependencies over locks in element loops.
- Use standard atomics, mutexes, RAII locks, condition variables, semaphores, latches and barriers. Justify shared locks by measurement. Avoid recursive locks. Establish lock order and release locks before IO, callbacks or job waits. Require dedicated design for custom primitives, specify any requested unit tests in the task and require evidence for lock-free complexity.
- Default to sequential consistency. Justify weaker ordering, e.g. relaxed independent counters, acquire/release publication or acquire-release updates. Respect atomic reference lifetime and alignment. Never use `volatile` for synchronization.
- Restrict TLS to worker identity and context, scratch cursors, tracking and profiling buffers. A migrating job cannot rely on its original worker's TLS. Keep borrows valid through completion.
- Use continuations or dependencies. Never block a worker waiting for dependent jobs, except in [adapters for third-party libraries](design/jobs.md#third-party-adapters), whose waiting job helps run them. Use explicit completion and cooperative cancellation. Never detach threads. Drain or safely cancel outstanding work before teardown.

## Runtime pipeline

These are logical stages. The application handles the platform stage on the main thread [before the frame graph](design/app.md#frame-loop). `JobGraph` dependencies determine ordering and overlap of the others. Rendering and presentation handle the packet of the previous frame [while simulation runs](design/runtime.md#frame). Profiles may omit stages, including rendering and presentation for headless execution.

| Stage | Work |
| --- | --- |
| Platform | Measure frame time, process events and collect input. |
| Begin frame | Prepare frame resources and begin diagnostics. |
| Streaming | Publish completed requests at safe points and schedule more work. Background processing continues across frames. |
| World update | Apply pending structural changes in batches. |
| Simulation | Execute the systems of each active world. |
| Extraction | Publish changes to rendering, audio and other consumers. |
| Rendering | Prepare views, build the RDG, record and submit commands. |
| Presentation | Present rendered frames. |
| End frame | Collect statistics, retire completed resources and reclaim scratch only at [safe boundaries](engineering.md#retirement-boundaries). |

Keep real time, application time and per-world simulation time independent. Use the [steps and limits](design/runtime.md#time) of the runtime design. Pausing one world's simulation leaves input, rendering and the application running. Load and unload worlds asynchronously with overlapping lifetimes. Keep the application responsive and able to render loading screens during transitions.

## Rendering pipeline

```mermaid
flowchart LR
    ECS[ECS world] --> Extract[Render extraction] --> Scene[Render scene]
    Scene --> Renderer --> RDG --> RHI --> GPU
```

The [render design](design/render.md) and its companion documents define the details.

Each [game UI context](design/ui.md#packet-ownership) owns two draw packets independently of scene packets. After platform input routing, the [frame graph](design/runtime.md#frame) runs simulation, then `update_ui` and `extract_ui`. The next `render_begin` publishes the completed packets. Menus can render without a world and persist through world transitions. [Rendering](design/render.md#game-ui) matches world planes and projected prompts to the corresponding camera snapshot. World planes use scene depth. Projected prompts and screen widgets use the output-resolution overlay.

- Extraction systems in `simulation` collect changes in a [frame packet](design/render.md#scene-and-frame-packet). The next frame applies it to a persistent render scene per world. Its data stays on the GPU and only changes are uploaded. Each camera, window or preview has its own renderer.
- `Renderer` is a polymorphic interface with implementations for the game, previews and baking. Effects are built in and controlled by settings. Content customizes the image through materials, VFX, screen effects and UI Shaders. [RDG](design/rdg.md) tracks dependencies between passes and manages barriers and temporary resources.
- Drive rendering from the GPU with bindless textures, large shared buffers, compute shaders, GPU culling and indirect draws. Bind buffers and shader writes through [descriptor sets](design/rhi.md#binding). Upload textures through the [`Uploader`](design/rhi.md#uploads). Parallelize view preparation and command recording. Retire resources explicitly across multiple GPU frames in flight.
- Write engine shaders in HLSL and [compile them offline](design/shaders.md). Generate C++ bindings from their declarations. Users author materials, VFX, screen effects and UI Shaders as graphs, from which tools generate HLSL. The runtime never compiles shaders. The game uses [physically based, deferred rendering](design/render-deferred.md), previews a simple forward path.
- Use the low-level RHI with Vulkan first. Accommodate DirectX 12 and Metal as needed. Support quality profiles and hardware capability tiers. Defer optional ray tracing.

Design the RHI for explicit synchronization, capability discovery, descriptor indexing, indirect draws, multithreaded recording, asynchronous transfers and profiling. Support optional mesh shaders. Evaluate variable rate shading and work graphs separately. Isolate platform assumptions and make resource limits configurable. The [RHI design](design/rhi.md) defines the hardware requirements and API. After a [device loss](design/rhi.md#device-loss), let systems save critical data, then shut down normally.

## Handles and pools

A handle identifies a resource. Copying it never allocates, changes a reference count, transfers ownership or guarantees residency. Use opaque types at subsystem boundaries, e.g. `struct Buffer;` and `using BufferHandle = Handle<Buffer>;` in `wmoge::rhi`. Internal indices may remain local.

**Handle contract.** Default to an encapsulated 64-bit `Handle<T>` with private `u32` index and generation, controlled construction, cheap equality and hashing, trivial copy/destruction and standard layout where applicable. No embedded pointers or pool dependency. Justify compact alternatives by measurement. Zero generation is null, one is the first live generation and index zero is usable. `is_null()` and explicit boolean conversion test identity presence only.

**Resolution.** The originating pool is implicit. Qualify cross-domain references explicitly, e.g. world plus local entity. `pool.is_valid(h)` checks bounds, occupancy and generation. A different pool can have matching bits. `get` requires a live object and `find` allows absence. Internal fast paths need established safety. Validation alone cannot protect a borrow against concurrent destruction.

**Invalidation.** Advance generation on logical destruction. Distribute reuse where appropriate, detect exhaustion and retire slots where identity reuse would violate guarantees. Never wrap into a live stale identity. `clear()` invalidates every outstanding handle even after reuse. Check double destruction, foreign ownership where supported, pool exhaustion and outstanding resources.

| Pool | Storage and contract |
| --- | --- |
| `FixedPool<T, N>` | Embedded bounded stable slots. No fallback. |
| `BoundedPool<T>` | Stable slots in one allocation. Capacity is set once. |
| `Pool<T>` | Paged stable slots with explicit provisioning by default. Allow fixed externally supplied backing. |
| `DensePool<T>` | Packed iteration via a slot table. Removal can relocate another object. |
| `RefCountedPool<T>` | Owner-managed explicit retention. Zero-count policy belongs to the owner. |

The [Core pool API](design/core.md#handles-and-typed-pools) starts with stable inline, single-allocation and explicitly provisioned paged pools. An optional identity tag separates public handles from stored backend types. Defer externally supplied backing for `Pool<T>`, automatic growth and specialized variants until justified. Separate metadata from aligned storage where beneficial. Construct only live slots with `emplace` and end lifetime with `destroy`. Support `reserve`, `clear`, `size`, `capacity` and batch operations as needed. Report exhaustion. Only explicitly configured, budgeted pool growth may acquire pages automatically.

- **Borrowing.** Use temporary references, pointers or spans. Document invalidation on mutation and relocation. Resolve once per operation where practical. Prefer direct iteration for bulk work. Pools use external synchronization by default. Publish stable read phases, partition writes or queue changes. Coordinate destruction with readers.
- **Assets.** `acquire` establishes retained demand, `retain` increments and `release` decrements. Prevent overflow, underflow and destruction with outstanding retains. Track imbalances in development. Use atomics only when needed. Zero demand permits caching until safe eviction. Track residency and pending IO/GPU usage separately. Prefer batch or region retention for ECS streaming.
- **Backends.** RHI resources have one logical owner and no reference counting. The device owns physical pools. Use `take` and `adopt` for explicit transfer and clear the source. Invalidate handles immediately on destruction, then retire storage after recorded and submitted uses are resolved. Use opaque handles and private implementations for graphics, physics and audio without per-resource inheritance or downcasts.
- **Other ownership.** Prefer values, typed pools and arenas. Permit a move-only allocator-backed `ScopedPtr<T>` only for justified exclusive ownership such as bootstrap or adapters. Defer implementation until needed. Keep its allocator alive.

## Schemas and generated data

The [Schema design](design/schema.md) defines the language, generated types and data formats behind these rules.

**Schema first for persistent data.** Put `.wgschema` files in each owning module's `schemas/`. Define authored assets, serializable gameplay and prefab data, persistent ECS components and [settings](design/config.md) there. Keep algorithms, services, allocators, live resources and transient components in handwritten C++. Map existing math and value types explicitly.

Keep the [language](design/schema.md#language) small, declarative and easy to parse. Use WMOGE C++ type names where practical. **Composition only. Schema inheritance is excluded.**

Support fixed-width primitives, mapped values, enums, flags, structs, components, assets, strings, arrays, optional fields, typed asset and object references and defaults. Components contain no strings or growable arrays. Managers own variable-size data. Use attributes for validation, renames, cooking and editor UI (display names, categories, ranges, tooltips and visibility). Keep validation independent of presentation. Exclude maps, unions, executable behavior, arbitrary templates, constructors, destructors, pointers, native references, process-local identities, platform widths and implementation-specific containers.

### Generation and loading

The offline C++20 schema compiler runs on the build host, including during cross-compilation. Bootstrap it from handwritten foundations independent of generated engine code. Produce deterministic, readable plain C++20 types and external helpers or traits. Provide source diagnostics, incremental dependencies, unchanged output timestamps where practical and correct DLL visibility. Follow the [generated code and retail isolation policy](design/build-system.md#07-generated-code-and-retail-isolation). Shader generation remains separate and can share utilities.

| Representation | Generation and dependencies |
| --- | --- |
| Editable source | Generate editable types and full type descriptions. General code uses these for YAML and JSON files, validation, dependency discovery and property editing. Text files store only values that differ from their default. |
| Cooked retail | Generate compact target layouts or specialize through processors. **Strip editor-only fields and metadata during cooking** so retail data loads directly. No source parsing, cooking or field descriptions in Shipping, only small loading tables. |
| Live resource | Handwrite behavior, device objects, handles and residency state. Resolve references through the loading tables. |

Separate development serializers, reflection and validators from runtime targets through build dependencies. Shared declarations must agree across editor and runtime DLLs. Combine generated infrastructure with specialized mesh, texture, shader, audio, animation and scene processors. Cache derived data in the DDC (Derived Data Cache).

Resolve cooked payloads through the [asset manifest](#asset-manifest-and-loading). Use bounded temporary compressed storage and decompress into pooled destinations where possible. Prefer immutable base-relative offsets with explicit alignment, count and bounds checks. Permit validated pointer fixups in writable storage, direct loading into ECS chunks or staging buffers, and specialized reconstruction for device objects. Avoid per-field parsing, redundant copies and per-object allocation. Complete backend initialization before publication.

Specify byte order, widths, padding and alignment. Generate checks for size, field offsets, layout and required triviality. Validate external bytes, offset arithmetic and reference bounds before access. Establish C++ object lifetimes correctly. Layout assertions alone cannot make arbitrary bytes safe.

### Metadata, identity and evolution

- Register generated metadata explicitly at module initialization without static constructors. Validate it and freeze the registry before execution. Identify types by their [full name](design/schema.md#identity-and-changes), stored as a `StringId`. Schemas list old names after a rename. The schema compiler can derive a UUID from the name where one is needed.
- Keep only required type, layout, component and dependency metadata and the names of settings in Shipping. Generate field inspection, defaults, property editing, source locations and rich validation for development. Exclude general method invocation. Scripts call only [declared functions](design/schema.md#script-apis).
- Keep authored identifiers stable across moves and renames. Use named fields with explicit rename support. Defer migration functions. Version authored schemas, cooked layouts, processors and packages independently of releases. Never migrate cooked data. Invalidate affected DDC entries and recook incompatible derived data. Reject unsupported packages with `VersionMismatch`. [Player saves](design/save.md#compatibility) store fields by name and stay compatible after release.
- Generate asset dependency lists, compact cooked indices and entity remapping data. Never persist runtime handles. Group world data by component composition where useful, acquire region dependencies in batches, load chunks, resolve references and publish. Separate cooked layouts from live ECS storage where access patterns differ. Keep high-volume components simple, trivially destructible and batch-relocatable without implicit ownership.

## Content pipeline

The [asset design](design/asset.md) defines files, cooking, packages and loading.

Engine, plugins and games can each own [content](engineering.md#projects-and-modules). Plugins register runtime loaders for cooked data. Their [development parts](design/plugin.md#development-parts) add asset types, importers and processors.

| Texture | Mesh | Material | VFX | Scene | Region | Prefab |
| --- | --- | --- | --- | --- | --- | --- |
| `.wgtexture` | `.wgmesh` | `.wgmaterial` | `.wgvfx` | `.wgscene` | `.wgregion` | `.wgprefab` |

See [all extensions](design/asset.md#files) and [file conventions](coding-style.md#files).

```mermaid
flowchart LR
    Source[Source files] --> Import[Import] --> Assets[Asset files]
    Authored[Authored content] --> Assets
    Assets --> Cook[Validate and cook]
    Source --> Cook
    Cook <--> DDC
    Cook --> Packages[Retail packages]
    Packages --> Load[Async loading]
    DDC --> Adapter[Development asset source] --> Load
    Load --> Live[Live resources]
```

### Identity and reimport

- Keep asset files and their sources under version control. Each [asset file](design/asset.md#asset-files) holds its UUID, source, import settings and data. There are no sidecar files. Reference assets by stable UUID through `PersistentId<T>` independently of paths.
- Import validates a source and creates asset files. It converts nothing. One source can produce many assets, and each names its part. Importing again keeps existing IDs and settings.
- **Never change source files.** Settings in the asset file control the result. Defer manual edits of imported content.
- Maintain a rebuildable local index for discovery, automatic dependency tracking and reverse lookups.

### Cooking and delivery

Cache cooked results in the DDC. Rebuild only affected content when sources, settings, inputs or [layout and processor versions](#metadata-identity-and-evolution) change. Use the same target-specific cooking infrastructure for live editor previews and packaging.

Packages contain the [roots](design/asset.md#packages) of a game and everything they reference. Build dependency lists automatically from references. Strip authoring metadata during cooking. Runtime loaders consume cooked data exclusively.

### Asset manifest and loading

The asset manager uses a manifest covering every asset in the active content set. Keep only the metadata needed to resolve an asset by ID, identify its type and locate its cooked payload. The manifest also contains the direct dependencies of each asset, so the runtime loads whole graphs in parallel. An asset is used only after it and its dependencies are loaded.

| Profile | Manifest and storage |
| --- | --- |
| Shipping | Ship the manifest and compressed packages. Manifest entries resolve to package locations. Load assets exclusively from packages. |
| Editor and development | Support loose cooked assets alongside packages. A development-only adapter exposes DDC entries through the same package interface, with one binary file per cooked asset. Preview changes without building a package. |

Keep DDC access behind the adapter so runtime code stays independent of development modules. Both sources use the same budgeted asynchronous [loading and publication path](#generation-and-loading).

### User packages

Players will be able to add packages made by others. The format is [prepared](design/asset.md#user-packages), and a later design settles the details. These rules are fixed.

- **Assets only.** Allow scripts, script data, material instances, textures, meshes and scenes. Exclude native code, new schemas, and new materials or graphs, which need shader compilation.
- **Known types only.** Reject packages with unknown types or outdated layouts. Cooked data is [never migrated](design/schema.md#identity-and-changes), so packages must be cooked again after a layout change. Authors therefore need the cooking tools.
- **Untrusted data.** Check values as well as offsets while loading. A checksum detects damage, not deliberate changes.
- **Limited scripts.** Scripts reach only the functions a game exposes, without direct file or network access.
