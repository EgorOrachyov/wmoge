# Jobs

[Architecture](../architecture.md#execution-and-synchronization) · [Platform](platform.md) · [IO](io.md) · [Memory](memory.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`jobs` is one L1 runtime module under `engine/code/runtime/jobs/` and depends on `core`, `di` and `platform`. It owns the worker threads and runs two kinds of work on separate groups of workers. Public headers live under `include/wmoge/jobs/` and use namespace `wmoge::jobs`.

| Work | Form | Goal | Use |
| --- | --- | --- | --- |
| Frame jobs | A static `JobGraph`, declared in YAML, compiled at startup and run every frame | Finish as soon as possible, as soft real-time work | Simulation, extraction, rendering |
| Background tasks | Independent submissions with a completion | Steady progress within a fixed budget | Decompression, streaming preparation, cooking |

| Header | Type | Responsibility |
| --- | --- | --- |
| `job_system.hpp` | `JobSystem` service | Workers, scheduling, graph execution and tasks |
| `job_registry.hpp` | `JobRegistry` | Jobs registered by C++ code |
| `job_graph.hpp` | `JobGraphDesc`, `JobGraph`, `JobGraphInstance` | Loaded description, frozen topology and state of one run |
| `job_context.hpp` | `JobContext` | Range, worker index, scratch and cancellation for running code |
| `task.hpp` | `TaskDesc`, `Completion`, `CompletionQueue` | Background submission and its result |
| `nested.hpp` | `NestedJobGroup` | Nested jobs for third-party adapters only |
| `priority.hpp` | `Priority` | Queue order shared by jobs and tasks |
| `jobs_services.hpp` | — | [Service declaration and registration](di.md#module-integration) |

`runtime` loads the [YAML profiles](#registration-and-profiles) that define each graph. `ecs` orders systems within a world, and an adapter in `runtime` [turns that order into a graph](#world-graphs). `rdg` orders render passes. `jobs` knows none of them.

Exclude fibers, coroutines, futures, task dependencies and changes to a running graph.

## Rules for job code

- **Never wait inside a job.** Do not wait for other jobs, completions, files or the GPU. Express the wait as a graph dependency or submit the next step after completion. Short locks are allowed. Background tasks in tools may also [block on files](io.md#files-and-blocking-operations).
- Do not call `execute` or run nested parallel loops inside a job. Split the work into a preceding node that prepares it and a parallel node that performs it. Only [third-party adapters](#third-party-adapters) are exempt.
- Job functions return nothing. A frame job records recoverable failures in its data for a later node, and the graph always runs to completion. A background task [reports them](#background-tasks) in its completion.
- Aim for frame chunks between 50 µs and 1 ms. Smaller ones waste scheduling, and longer ones delay urgent work. Background chunks may run longer but should check for cancellation.
- Never hold a lock while calling `submit`, because [serial mode](#main-thread) runs the task inside the call.
- Start each function with a [profiling scope](core.md#profiling).

`JobContext` provides the item range, chunk index, worker index and a scratch allocator that is reset after each chunk. Jobs in a [nested group](#third-party-adapters) use a second one, so they never reset the memory of the job that waits for them.

Scratch pages come from one shared pool, reserved at initialization with four pages of 64 KiB per worker and the main thread. One request must fit in a page. Applications can change both values, and tools use 512 KiB pages for [dense compression](compression.md#operations). The pool never grows. Use `try_allocate` where a job can handle exhaustion, because `allocate` is [fatal](memory.md#scratchallocator).

Data for later jobs belongs in storage owned by the consumer or in [frame scratch](../engineering.md#retirement-boundaries). The main thread has worker index 0. Frame workers follow, then background workers, so `get_worker_slot_count()` sizes per-worker arrays.

Merge parallel results by chunk index rather than worker index when order matters. Chunk ranges depend only on the item count and grain, so merged results are repeatable.

### Third-party adapters

Some libraries, such as Jolt, block their caller while they create and run dependent jobs, partly from inside other jobs. `NestedJobGroup` lets their adapters run these on engine workers.

- A job creates the group and is its owner. `initialize(capacity)` takes storage for unfinished jobs from the owner's scratch. The owner and jobs in the group call `add(function, data)`, which returns `OutOfCapacity` when full.
- A nested job that calls `context.fail` reports to the background task of the owner.
- `wait()` belongs to the owner. It runs waiting jobs of this group only, sleeps while the remaining ones run elsewhere, wakes when they add more, and returns when none is waiting or running. Idle workers of the same worker group help.
- The adapter tracks dependencies between library jobs and adds a job only once it is ready.
- Jobs in a group never wait and never create another group. Every added job can therefore run at once, so `wait` cannot deadlock.
- Main-thread jobs cannot own a group, except in serial mode.

Only adapters for third-party libraries may include `nested.hpp`. Engine and gameplay code uses graph nodes.

## Job graphs

```mermaid
flowchart LR
    Update[update worlds and assets · main thread] --> Sim[simulation · subgraph per world]
    Update --> Prepare[prepare rendering · parallel]
    Prepare --> Record[record commands · parallel]
    Record --> Submit[submit · single]
    Sim --> End[end frame · main thread]
    Submit --> End
```

The [runtime design](runtime.md#frame) defines the jobs of a frame.

| Node | Behavior |
| --- | --- |
| Single | Runs once on any worker |
| Main thread | Runs once on the main thread, for example for windowing |
| Parallel | Reads its item count when it becomes ready, then runs chunks of `grain` items. Zero items complete at once |
| Subgraph | Reads a list of `JobGraphInstance` values with repeat counts when it becomes ready. Runs different instances concurrently and repeats of one instance in sequence. Completes after all of them. A count of zero skips the instance |
| External | Runs a start function that receives a completion token. Completes when another system signals the token |

### Registration and profiles

**Register jobs in C++ and declare graphs in YAML.** C++ describes what a job does. A YAML profile decides which jobs run and in what order. C++ code never adds nodes or dependencies to the frame graph.

| C++ registration | YAML profile |
| --- | --- |
| Name, node type and functions | Jobs included in the graph |
| Declared resource access | Dependencies between them |
| Default grain and priority | Optional grain and priority overrides |

```cpp
WG_TRY(registry.add_parallel("animate"_sid, &animate_range, {
    .count  = &count_animated,
    .grain  = 32,
    .reads  = {"transforms"_sid},
    .writes = {"poses"_sid},
}));
```

```yaml
# Names are illustrative
graph: frame
jobs:
  - name: simulate
  - name: animate
    after: [simulate]
    grain: 64
  - name: extract
    after: [animate]
```

- **Registration.** `JobRegistry` is a plain object. `runtime` provides the one for frame jobs as a service, which engine modules and application executables fill during initialization. Plugins cannot. A registration can include the data that is passed to the job. Reject duplicate names. Compiling the first graph from a registry freezes it.
- **Loading.** `runtime` loads the [selected file](runtime.md#files), where a project file replaces that of the engine, and produces a `JobGraphDesc`, a plain list of nodes and dependencies. Shipping loads the same profile in cooked form. `jobs` never reads files or YAML.
- **Every graph comes from YAML.** Frame graphs use job profiles and [world graphs](#world-graphs) use the game's system list. A job appears at most once in a graph.
- **Changes need a restart**, not a rebuild. The topology stays frozen after initialization.

**Compilation.** `compile(registry, desc)` returns an immutable `JobGraph` that uses the allocator of the registry. Every build rejects unknown jobs, duplicates, dependencies on jobs outside the graph, invalid overrides and cycles. Report all errors together, with the profile and job names. Debug and Development also check [declared access](#access-declarations) and log registered jobs that no profile uses. Several instances can share one graph.

`JobGraphDesc` also lets the module's unit tests run without YAML. The M03 sample fills it in C++ until M04 provides configuration loading. Applications must not do this.

### World graphs

Game YAML already [selects and orders the ECS systems](../architecture.md#world-execution) of a world, including systems from plugins. During initialization, the adapter in `runtime` translates each world definition into its own `JobRegistry` and `JobGraphDesc`, then compiles them. `ecs` stays independent of `jobs`.

- Each system becomes one single or parallel node, following its [level of parallelism](ecs.md#parallelism). A parallel node reads its number of batches when it becomes ready, so it follows changes in entity count.
- Dependencies follow from the order of the list and the declared access. Only systems that conflict wait for each other.
- A parallel system that receives [messages](ecs.md#messages) gets an additional node before it, which groups them by target.
- Each [synchronization point](../architecture.md#world-execution) becomes a single node ordered after the systems before it and before the systems after it.
- The `logic`, `tick` and `frame` [lists](runtime.md#system-lists) become separate graphs. Worlds with the same definition share them. Each world has its own instance, which binds its data.
- `ecs` validates component access itself, so these nodes carry no [access declarations](#access-declarations).
- Nodes are named by their position in the list, because registered systems keep no text.

`runtime::WorldGraph` holds all graphs of a definition, and `WorldGraphInstance` runs them for one world with the same result as `ecs::run`. A system finds its messages, commands and chunks as before, so it does not know which of the two runs it.

**Lists.** Three subgraph nodes run the lists in sequence. `simulate_logic` runs the `logic` instance of each active world once, or not at all while it is paused. `simulate_ticks` repeats the `tick` instance once per tick [due in this frame](runtime.md#time). `simulate_frame` runs the `frame` lists. The first node of a world graph begins the run with its time step, and the last one ends it. Worlds never wait for each other between ticks, only between lists.

### Execution

**Instances.** `JobGraphInstance` holds counters for one run and a data pointer per node. Allocate it and bind the pointers at initialization, or when its world is created. An instance cannot run twice at the same time.

**Running.** `execute(instance)` runs on the main thread and returns when every node has completed. A node becomes ready when its dependencies complete. Nothing is allocated.

**Skipping.** A node may have a `should_run` function, evaluated when it becomes ready. A skipped node still completes, so its successors run. Use it only when existing outputs remain valid.

**External completion.** Each token is valid for one run and must be signaled exactly once, from any thread. A stale or repeated signal is a programming error, enforced in every build. The [IO notification function](io.md#asynchronous-requests) can signal it. The start function stores the token where `user_data` leads to it. If a node starts several requests, count them down and signal after the last. The frame waits for these nodes, so use them only for work that must finish within the frame.

### Access declarations

Registered jobs may list named resources that they read and write. These stay in C++ because they describe the code, so they also catch a dependency missing from a profile. In Debug and Development, `compile` rejects two nodes that touch the same resource, at least one as a writer, without a dependency path between them. The error names both nodes and the resource. Resources and unused jobs appear as [numeric IDs](../coding-style.md#strings-and-identity), because registration keeps no text. A subgraph node declares access on behalf of its instances.

Declarations do not create dependencies and have no runtime cost. Undeclared access goes unnoticed, so continue to use thread sanitizer builds. ECS declarations inside a world remain [mandatory](../architecture.md#world-execution).

## Main thread

During `execute`, the main thread runs only main-thread nodes. When none is ready, it sleeps until one is or the graph completes. It never runs worker jobs or background tasks.

This keeps main-thread timing easy to read and platform work responsive. Its core is often idle during a frame, which leaves room for IO, audio, driver and OS threads.

**Serial mode.** With both worker counts set to zero, the calling thread runs everything in a fixed order. `execute` runs all nodes. `submit` runs a background task and publishes its completion before returning. A task submitted from inside a job runs right after that job's function returns, which avoids recursion. Waiting for a queue therefore never hangs. Cancelling a waiting task cannot be tested this way. Use it for debugging, tests and comparison. This is the only exception to the rule above.

## Background tasks

```cpp
WG_TRY(m_job_system.submit({
    .function  = &decompress_block,
    .data      = &block,
    .priority  = jobs::Priority::Normal,
    .queue     = &m_completions,
    .user_data = block_index,
}));
```

A task runs a function once, or in chunks if `count` and `grain` are set. Any thread may submit, including jobs. Tasks follow the same contract as [IO requests](io.md#asynchronous-requests).

- Tasks use a fixed pool of 4,096 by default. Submission reserves a slot and queue space, or returns `OutOfCapacity` and submits nothing from the batch. All tasks of a batch share one completion queue, because a reservation cannot be undone.
- Each accepted task produces exactly one `Completion` with its handle, status and `user_data`. Its data must stay valid and untouched by the owner until that completion is polled.
- A task reports a failure with `context.fail(status)`. The completion carries the first reported error, and chunks that have not started are skipped. Without an error, the status is success or `Cancelled`. Frame jobs have no completion, so calling `fail` there is a programming error, enforced in every build.
- The slot is released just before publishing, and `cancel` ignores stale handles.
- `cancel(handle)` is a request. A waiting task completes as `Cancelled`. A running one skips remaining chunks, and long functions check `context.is_cancelled()`.
- Multi-step work submits its next step after polling the previous completion, for example read, decompress, then integrate. The consumer owns this sequence and its error handling.

`jobs::CompletionQueue` is the Core [`CompletionQueue<T>`](core.md#completion-queues) with a task completion record.

## Workers and scheduling

Workers are [Platform threads](platform.md#threads) with 512 KiB stacks. Two groups divide the logical cores minus one.

| Group | Runs | Default count |
| --- | --- | --- |
| Frame workers | Frame jobs only | The remainder, at least 1 |
| Background workers | Background tasks only | A quarter of the total, rounded down, from 1 to 4 |

For example, 8 logical cores give 6 frame workers and 1 background worker, and 16 give 12 and 3. Applications can set both counts.

**Dedicated groups are the default for games.** Background work has a fixed budget, so a long task never takes a worker from the frame, and a busy frame never starves streaming. Frame workers may be idle while background tasks wait. Accept that cost for stable frame times. Run both groups at normal OS priority, because a paused low-priority thread holding a lock could stall the main thread.

**Shared workers for editor and tools.** Where occasional spikes are acceptable, `WorkerMode::Shared` creates one group that runs both kinds of work. Frame jobs come first, and background tasks use every free worker. Long tasks can delay a frame in this mode. Submitting code is identical in both modes.

Revisit the split and the counts with measurements once streaming runs in a real scene.

- Each group has one queue per priority, served first in, first out, in the order `High`, `Normal`, `Low`. After 64 consecutive chunks of higher priority, a worker takes one waiting chunk of lower priority.
- One mutex per group protects its queues. A parallel job occupies one entry, and workers claim its chunks through an atomic counter without the lock. After each chunk, a worker checks whether more urgent work is waiting.
- An idle worker spins briefly, then sleeps. New work wakes only as many workers as it has chunks.

Replace the shared queues only if profiling shows lock contention at realistic chunk sizes.

**Execution context.** Before each chunk, the worker sets the Core [execution context](memory.md#tracking-and-bootstrap) and restores the previous one afterwards. Frame jobs may neither allocate from the heap nor block on files. Background tasks may block on files only if the application sets `allow_blocking_io`, which tools and the editor do.

**Ordering guarantees.** Completing a node makes its writes visible to its successors, and completing a task makes them visible to the thread that polls it. Independent work may run in any order. Within one job, chunks have no order.

## Lifetime

`JobSystem::initialize` creates workers, queues, pools and scratch pages. Nothing is allocated afterwards. If a thread fails to start, stop and join the others and return the failure.

Consumers shut down first, following [DI order](di.md#lifecycle), and cancel and drain their tasks. `shutdown` rejects new work, requires that no graph is running, finishes active tasks and joins workers. Tasks that submit more work meanwhile get `Cancelled`. Outstanding tasks at that point are a programming error, reported in Debug and Development.

`JobSystem::get_stats` reports run and waiting times, queue depth and worker utilization since the last reset. `JobGraphInstance::get_node_stats` reports the last run of one node. Both are zero when [statistics](../engineering.md#performance-measurement-and-validation) are disabled.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Shared queues with atomic chunk claiming | Simple to verify and strict about priority. Many tiny jobs would contend on the lock | Work stealing scales further but is hard to verify and only approximates priority |
| Dedicated background workers in games, shared in editor and tools | Fixed budget and stable frame times. Frame workers can idle while background work waits. Revisit with measurements | Sharing everywhere uses more of the machine but lets long tasks delay frames. OS priorities risk stalls when a paused thread holds a lock |
| Main thread runs only its own jobs | Predictable main-thread timing. Its core can be idle during a frame | Helping with frame jobs uses that core. Helping with everything can delay the frame |
| Independent tasks with completions | One contract for IO and Jobs, with no dynamic graph. Consumers write their own step sequences | Task dependencies shorten chains but add storage, cycle checks and failure propagation. Graphs alone do not suit streaming |
| Jobs registered in C++, graphs required in YAML | Order and tuning are visible in one file and change without a rebuild. Mistakes appear at startup rather than at compile time | Building graphs in C++ is checked earlier but scatters the frame order across code. Allowing both gives two sources of truth |
| One graph node per ECS system | Independent systems overlap and one scheduler runs everything. Changing the order needs a restart | Running systems in sequence loses overlap and needs waits inside jobs. A separate ECS scheduler duplicates scheduling and needs a dynamic API |
| Repeat count per subgraph instance | Each world runs the ticks it needs without waiting for other worlds | A separate simulation graph per tick makes all worlds wait. A single tick per frame slows the game on long frames |
| Task failures in the completion | Same handling as IO, and a failure cannot pass as success. Frame jobs follow a different rule | Recording failures only in task data relies on every consumer checking it |
| Serial mode runs tasks inside `submit` | Waiting never hangs and runs are repeatable. Callers must not hold locks | Running tasks on an explicit call can hang waiting code. One worker per group still overlaps work |
| Optional access declarations | Finds missing dependencies at startup without runtime cost. Covers only what is declared | Mandatory lists are tedious and can still be wrong. Omitting them relies on sanitizers |
| `CompletionQueue<T>` in Core | One tested implementation. Adds a concurrent container to the approved Core design | Separate copies in IO and Jobs would drift apart |
| Separate graph and instance | One graph serves every world and is never modified | Combined state would duplicate topology per world |
| Workers equal to logical cores minus one | Uses the machine while leaving room for other threads | Reserving two cores gives more headroom but less throughput. Physical cores alone suit heavy math but leave capacity unused |
| No waiting in jobs, except third-party adapters | Waits stay visible in the graph and cannot deadlock. Work must be split into nodes | A total ban makes physics libraries hard to integrate. Nested loops everywhere hide waits |
| Nested job group for adapters | Physics uses the frame workers and stays visible in the profiler. More complex than a fixed range, which cannot express jobs created by other jobs | Separate physics threads compete for the same cores. Running physics in one job limits a large world to one core |
