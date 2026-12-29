# Engineering handbook

[Project goals](../README.md) · [Contributing](../CONTRIBUTING.md) · [C++ style](coding-style.md) · [Architecture](architecture.md)

## Priorities

1. **Architecture.** Give each system a clear responsibility, explicit dependencies and predictable ownership and lifetime. Keep the engine usable from a separate game repository without editing engine sources.
2. **Modularity.** Make boundaries enforceable through build targets. Keep subsystems testable and replaceable. Prefer composition, minimal dependencies and compile-time checks.
3. **Performance.** Set budgets for critical paths during design. Consider data layout, CPU and GPU utilization, memory traffic and synchronization early. Measure specialized optimizations.

Correctness is a baseline. Favor maintainability, simplicity, extensibility and productive workflows in that order when trade-offs remain. Keep the process practical for an independent developer. Design high-volume work around data access and batching from day one and report failures early with actionable diagnostics.

Use the [showcase game](../README.md#project-goals) to prioritize work. Long-term needs include GPU-driven rendering, animation and IK, collision and character movement, spatial audio and occlusion, enemy perception and navigation, scene hierarchies, prefabs, serialization, asset cooking and streaming, editing and debugging tools. Large open worlds, multiplayer, procedural world generation, commercial distribution, a marketplace and broad genre or hardware coverage are outside the initial scope. Early API and asset format changes are expected. Retire obsolete implementations promptly.

Study [published research and talks](references.md) on practices from RAGE, RE Engine, Northlight, CryEngine, Unity and other engines. Evaluate them against WMOGE's workload, team size and constraints.

## Design before implementation

**Discuss each significant subsystem with the owner and obtain explicit approval of its documented design before writing implementation code.** Substantial implementation also requires an approved [GitHub issue](../CONTRIBUTING.md#issues-and-milestones). This applies to contributors and AI assistants. Return to the owner before significant deviations. Routine maintenance and small fixes can use a shorter process.

1. State the problem, constraints and acceptance criteria in an issue. Research existing solutions and discuss alternatives.
2. Draft or revise the relevant subsystem document. Explain the trade-offs and resolve open questions with the owner.
3. After approval, break down the work in GitHub Issues. Keep detailed plans, checklists and progress there exclusively.
4. Implement and validate against the approved contract. Follow the [unit test policy](development.md#quality-and-validation). Update documentation with the change, then integrate and close the issue.

### Documentation map

Keep one authoritative location per decision. Use concise American English, GitHub Markdown, relative links and embedded Mermaid diagrams. Add examples where they clarify an API. Avoid redundant introductions, decorative content and duplicated rules.

| Location | Responsibility |
| --- | --- |
| Root README and contribution guide | Vision, current capabilities, eventual quick start, Git and issue workflow |
| This handbook and [C++ style](coding-style.md) | Design process, layout, language and source conventions |
| [Architecture](architecture.md) and [Development](development.md) | Engine architecture and, separately, build, validation and CI conventions |
| [References](references.md) | Shared research, presentations and sources of architectural inspiration |
| `docs/design/<subsystem>.md` | One living document per significant subsystem, added as needed |
| [AGENTS.md](../AGENTS.md) | AI development instructions and approval rules |

Group related features in one design. Cover overview, goals, non-goals, requirements, architecture, public API, data structures, ownership and lifetime, thread safety, error handling, performance, dependencies, optional testing notes and references. Omit irrelevant sections. Embed important decisions with status, context, choice, rationale, alternatives and consequences. Avoid standalone records for every decision.

Keep handwritten docs on GitHub. CI will publish generated Doxygen HTML to `gh-pages` and keep generated documentation off `main`.

## Repository layout

This is the target layout. Create directories only when needed.

| Path | Contents |
| --- | --- |
| `.github/` | Issue forms, pull request template and workflows |
| `cmake/`, `scripts/` | CMake helpers and development automation |
| `deps/` | Third-party dependencies and notices |
| `docs/` | Handbook, designs and branding under `icons/` and `media/` |
| `engine/code/runtime/`, `engine/code/dev/` | Runtime modules and reusable headless development modules |
| `editor/code/`, `launcher/` | Editor host and APIs, generic game launcher |
| `plugins/<domain>/<plugin>/` | Graphics, physics, audio, scripting, gameplay, importers, processors, baking and editor extensions |
| `tools/` | Standalone utilities such as asset and shader compilers |
| `templates/` | Starter projects for external games |
| `samples/` | Focused examples, integration demonstrations and small demo games |

Keep project-wide CMake entry points and presets, formatting, static analysis and Git configuration at the root. Tests live with their modules. Use sample games and scenes as [performance workloads](#performance-measurement-and-validation).

### Projects and modules

A **project** owns content, code or both. A **module** has one primary CMake target. Multiple modules can form [one shared library](architecture.md#modules-and-linkage). A **subsystem** is a logical responsibility that can span modules or share a module with related functionality.

Use the following optional directories. A content-only game can omit `code/` and CMake files entirely and use the prebuilt launcher. External games can also [build native plugins](development.md#workspace-and-external-games).

```text
<project>/
├── assets/
├── code/
│   ├── CMakeLists.txt
│   └── <module>/
│       ├── include/wmoge/<module>/
│       ├── src/
│       ├── schemas/
│       ├── generated/
│       │   ├── include/wmoge/<module>/
│       │   └── src/
│       ├── tests/
│       └── CMakeLists.txt
├── config/
├── sources/
├── shaders/
└── CMakeLists.txt
```

- Keep modules flat within each group regardless of [layer](architecture.md#runtime-layers). Engine and plugin projects group modules under `code/runtime/` or `code/dev/`, e.g. `engine/code/runtime/core/`, `engine/code/dev/cooking/` and `plugins/graphics/rhi_vulkan/code/runtime/rhi_vulkan/`. Other projects use `code/<module>/`, e.g. `editor/code/editor_api/`.
- Use singular module names with conventional exceptions such as `jobs`. Core can contain `memory/` and `containers/`.
- Keep public headers flat by default. Introduce subdirectories when useful and mirror them in `src/`. Private headers live with implementations.
- Each module has one CMake file and one primary [internal target](design/build-system.md#02-modules-and-validation), e.g. `wmoge_module_core` with alias `wmoge::core`. Optional local test executables use `wmoge_core_tests`.
- Split modules for meaningful responsibilities, independent reuse or testing, optional features, substantial dependencies, platform implementations or compilation boundaries. Keep the dependency graph acyclic.
- Keep original external files in `sources/`, engine-native assets in `assets/` and configuration in `config/`. Place the game's `.wgame` descriptor at its project root. Follow the [content pipeline](architecture.md#content-pipeline) for sidecars and reimport.
- Keep shader sources and shared CPU/GPU headers in `shaders/` for includes, permutations, reflection and C++ code generation.
- Commit [portable generated C++](design/build-system.md#07-generated-code-and-retail-isolation) under each owning module's `generated/` directory. Keep build-specific outputs under `build/<preset>/` and project caches, cooked assets, derived data, logs, profiling and temporary files under `.wmoge/`. Ignore these two output trees in Git.

### Dependencies and plugins

Develop architectural systems internally, including memory and resource management, job scheduling, ECS, reflection, asset management and processing, RHI, render graph, scene and runtime. Prefer maintained open-source repositories for fonts, codecs, mesh and image import, compression, shader compilation, windowing, graphics loaders, physics and testing.

Keep the monorepo's `deps/` tree unchanged pending the dependency audit. For future additions, vendor critical sources, allow pinned acquisition of selected development dependencies and use installed SDKs where required. Pin versions or revisions, review licenses and retain attribution. Evaluate maintenance, reliability, performance, portability, integration cost and transitive dependencies.

Use explicit target dependencies and private includes. Keep codecs and compression behind adapters, backend libraries in plugins and importers and source parsers in development targets. Require explicit review and a WMOGE wrapper for public header-only dependencies. Document any necessary upstream patches. Exclude vendored sources from first-party formatting and warning policies.

Keep contracts in engine modules and replaceable implementations in [plugins](architecture.md#plugins) such as `plugins/graphics/rhi_vulkan/`, `plugins/physics/physics_jolt/` and `plugins/audio/audio_openal/`. Design for [static and DLL builds](architecture.md#modules-and-linkage) from day one. Keep native types behind the boundary. Runtime interfaces remain appropriate for backend selection. Avoid virtual dispatch in tight per-element loops unless justified.

See the [rendering pipeline](architecture.md#rendering-pipeline) for RHI requirements.

## Runtime contract

Runtime is everything the distributed game executes, including continuous asset and world streaming, ECS simulation, rendering, animation, physics, audio, input and scripting. Apply these rules in Debug, Development and Shipping, including gameplay and backend plugins and all runtime code hosted by the editor. Prohibit [allocating STL facilities](coding-style.md#runtime-containers) in runtime code. Isolate diagnostic allocations. Editor UI, import, cooking, generators and tools can use richer metadata, full validation and allocating STL internally.

Design for concurrency from the first subsystem. Specify the owner, lifetime, access pattern, synchronization, allocation behavior and failure policy of each system. Keep frequently accessed data contiguous, separate cold data and batch work. Use simple construction and destruction. Avoid pointer graphs, per-object polymorphism and hidden waits. Move parsing, validation, conversion and metadata generation offline wherever practical.

| Phase | Allocation contract |
| --- | --- |
| Startup and initialization | Inject persistent allocators. Reserve tracked storage, pools and budgets before use. Constructors bind dependencies and establish basic state. Put fallible work in initialization. |
| Steady-state frames | Zero general-purpose heap allocations. Reuse pools, preallocated jobs, command buffers and frame scratch. No individual allocation per entity, draw, job or asset record. |
| Streaming | Preallocate normal working capacity at initialization. Allow explicit page expansion under pressure within hard budgets. Batch world changes and stage IO and decompression without frame stalls. |
| Shutdown | Retire outstanding users, destroy objects and release storage deterministically. |

Memory volume and work can scale with content. Keep streaming page expansion separate from steady-state frame allocations. Track unexpected system allocations during frame execution.

Integrate WMOGE allocators wherever third-party libraries support them. Otherwise isolate, document, budget and profile external allocations. Exclude libraries from critical runtime paths when their allocation behavior cannot meet the budget. Account for OS thread and synchronization setup separately.

## Performance measurement and validation

**Use sample games and scenes as benchmarks for now.** Repeat fixed camera paths with deterministic inputs, configurable complexity and warmup runs. Include streaming stress, long sessions and repeated load/unload cycles. Defer dedicated benchmark code and targets. If added later, keep microbenchmarks, throughput and worker-scaling tests with their modules.

Target **60 FPS (16.67 ms per frame)** for the showcase. Select reference hardware and resolution later. Set subsystem budgets during design. Account for CPU/GPU overlap and synchronization. Report latency, P95, P99 and worst spikes alongside averages. Profile optimized Development builds and confirm results in representative Shipping builds.

| Domain | Counters and timings |
| --- | --- |
| CPU and jobs | Frame and job times, worker utilization, waits and queue depth |
| GPU and rendering | Pass and frame times, draws, dispatches, triangles, visible objects and GPU memory |
| Simulation and audio | Entity and chunk occupancy, structural changes, physics time, bodies, contacts, audio time, voices and underruns |
| Content and memory | Load latency, cache hits, residency, IO throughput, decompression, pending requests and [allocator statistics](#accounting-and-diagnostics) |

Use first-party `WG_PROFILE_*` scopes for functions, named regions, frames and GPU commands. Keep integrations replaceable. Evaluate Tracy first, with RenderDoc and Nsight for graphics investigations. Plan a built-in development overlay independent of external profilers, historical aggregation and JSON or CSV export.

Enable CPU/GPU profiling in Development and optionally in Debug and Shipping. Keep statistics in both non-Shipping builds and optionally in Shipping. Check budgets in Development, optionally elsewhere. Keep expensive validation configurable outside Shipping. Disabled instrumentation must incur no unnecessary storage or argument evaluation.

Use runtime diagnostics and sample runs to check for leaks, forbidden allocations, unexpected pool growth, hard budget violations, failed reclamation and retail asset processing. Run applicable existing checks in CI when enabled. Hard violations may assert in development. Soft overruns generate diagnostic events. Keep absolute timings informational on shared runners. Record representative baselines, bottlenecks and before/after results in the issue. Recheck correctness and retain only justified optimizations.

## Memory and lifetime

Route every engine heap request through WMOGE. Prohibit direct `new`, `delete`, `malloc`, `free`, `realloc` and native memory calls outside approved memory infrastructure. Expose no reallocation API, hidden fallback or implicit growth. Keep memory blocks (address and byte extent), borrowed views, storage ownership and C++ object lifetime distinct.

Keep general policies here. When designing the memory subsystem, move detailed allocator contracts to `docs/design/memory.md`.

| Facility | Contract |
| --- | --- |
| `SystemAllocator` | Central native heap access. Isolate virtual memory reservation, commitment, decommitment and release behind private L0 primitives. `core` must remain independent of L1 `platform`. |
| `Allocator` | Injectable interface for individually released storage. Use concrete specialized allocators on hot paths without forcing individual free support. |
| `PageAllocator` | Recycle aligned logical pages of workload-appropriate sizes. Support bounded provisioning, synchronized shared acquisition and local caches. |
| `LinearAllocator` | Bump through a supplied `MemoryBlock` without expansion. Reset in bulk. |
| `StackAllocator`, `FixedStackAllocator<N>` | LIFO or scoped marker rollback over supplied or bounded inline storage. Limit worker stack use. Avoid `alloca`, variable-length arrays and input-sized stack buffers. |
| `PoolAllocator` | Recycle aligned fixed-size slots. [Typed pools](architecture.md#handles-and-pools) own object lifetimes. |
| `ScratchAllocator` | Paged temporary storage. Use worker-local cursors and page caches, then the shared provider. No global lock or system call on ordinary allocations. |

Compose allocators over supplied blocks or pages. Defer a general-purpose variable-size suballocator until justified. Default raw alignment to `alignof(std::max_align_t)`. Respect `alignof(T)`, document over-alignment support and request cache-line alignment explicitly. Require nonzero power-of-two alignment. Check byte counts, offset arithmetic and padding for overflow. Handle oversized requests explicitly.

**Required** `allocate()` returns storage or enters the fatal path. **Recoverable** `try_allocate()` returns null on exhaustion. Prefer recoverable paths at subsystem boundaries, including startup and streaming. Propagate `Status` or `Result<T>`. Allow documented eviction, deferral or degradation. Never silently exceed hard budgets.

Typed owners construct and destroy live objects using approved placement utilities. Raw storage release and bulk reset do not run arbitrary destructors. Prefer trivially destructible scratch data and explicitly manage other lifetimes.

### Retirement boundaries

| Storage | Earliest reuse |
| --- | --- |
| Scope or job scratch | Scope rollback or completion of all job-local uses |
| CPU frame scratch | Retirement of the frame epoch after every consumer finishes, regardless of which worker allocated it |
| Streaming scratch | Completion or safe cancellation of the owning operation |
| Render scratch | Completion of all render graph consumers |
| GPU staging and uploads | Actual submission retirement, tracked by fence or timeline |
| Resources, regions, worlds, engine and process services | Owner teardown after outstanding use ends |

Thread-local storage controls allocation locality. The epoch owns the pages. A producing worker may hand data to another worker through an explicit synchronization boundary. Never recycle pages just because the producer finished.

### Accounting and diagnostics

Track all WMOGE-managed allocations in Debug and Development, including those in tools and editor infrastructure. Distinguish system allocation records from aggregate suballocation counters.

Use `sys_alloc.allocate(size, WG_ALLOC_META("vk textures pool"))` or supply alignment before the metadata. Capture a stable label and `std::source_location` (file, function and line) without allocation. Preserve meaningful caller attribution through containers. Associate domains with allocators or contexts.

| Debug and Development | Required coverage |
| --- | --- |
| System heap and virtual memory | Track every allocation and release, source, label, size, alignment, allocator, thread, sequence and frame when available. Detect leaks. Include page backing allocations. |
| Pages, persistent suballocations, pools, linear and frame/job scratch | Account for every operation and bulk reset. Individual traces and source metadata are optional, recommended for persistent allocations. |
| Fixed inline stack storage | Optional accounting. Development-only STL outside WMOGE infrastructure is exempt. |
| Shipping | Compile out detailed tracking and metadata by default. Keep failure handling. |

Separate backing memory from logical usage to avoid double counting. Report CPU, GPU and shared memory distinctly. Track per-domain soft thresholds and hard limits, reserved, committed, used, free and peak bytes, counts, failures, page and pool occupancy, scratch use, padding, fragmentation and contention where measurable.

Use preallocated per-thread collection, deferred aggregation and bulk retirement events. Bootstrap the tracker without recursive allocation. Make call stacks, guard regions, poisoning, allocator mismatch and stale epoch checks configurable. Plan for editor inspection of allocator hierarchy, live budgets, leaks, allocation history, source filters and snapshot comparisons.
