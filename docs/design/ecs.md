# ECS

[Architecture](../architecture.md#worlds-and-scenes) · [Jobs](jobs.md#world-graphs) · [Runtime](runtime.md#system-lists) · [World](world.md) · [Schema](schema.md#components) · [Render](render.md) · [Plugins](plugin.md) · [Memory](memory.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`ecs` is one L2 runtime module under `engine/code/runtime/ecs/` and depends on `core` and `di`. It stores entities and components, and defines how systems access them. Public headers use namespace `wmoge::ecs`. Examples omit it for the access words.

| Object | Answers | Number |
| --- | --- | --- |
| `Registry` | What exists | One per program, frozen after startup |
| `WorldDefinition` | What runs, and in which order | One per kind of world, immutable |
| `World` | The data | Any number |

| Concern | Owner |
| --- | --- |
| Running systems on several threads, steps of time | Adapter in [`runtime`](runtime.md), with [`jobs`](jobs.md#world-graphs) |
| Clock, pause, scenes, regions, permanent object IDs, `Transform` and `Parent` | [`world`](world.md) |
| Other built-in components and systems, transform updates | [`simulation`](simulation.md) |
| Component layout and editing | [`schema`](schema.md#components) |

`ecs` has no relations between entities, no callbacks on changes and no components with virtual functions or dynamic data. Complex objects belong to a manager in [world data](#world).

## Entities and components

| Item | Contract |
| --- | --- |
| `Entity` | 64 bits with index and generation. Valid only in its world |
| Component | Plain data, from a schema or handwritten |
| Tag | Component without fields, such as `Enemy` |
| Component types | At most 256 |

**`Entity` is a weak reference.** After the entity is destroyed, `find` returns null and messages to it do nothing. There are no strong references, so nothing keeps an entity alive by accident. References that survive unloading or saving use an [`ObjectId`](world.md#object-ids), which `world` resolves.

## Storage

Entities with the same set of components form an **archetype**. Their data lives in 16 KiB chunks with one array per component:

```text
Chunk: [Entity...] [Transform...] [Velocity...] [Health...]
```

An entity with 128 bytes of components fits about 120 times. Removing an entity moves the last one of the chunk into its place.

- **Adding or removing a component moves the entity** to another chunk. Use a field for states that change often.
- **Companions.** A component can name others that always accompany it, for example the render instance of a mesh. They are present from the start, so nothing moves after loading.
- **Groups.** Every chunk belongs to one `EntityGroup`, usually a region. Chunks never mix groups. This makes unloading fast but leaves some chunks partly empty, so groups should not be small.

### Read-only arrays

Components can contain [arrays of any length](schema.md#read-only-arrays) that never change. Their elements lie outside the chunks, in one buffer per file.

| Entity from | Buffer lives |
| --- | --- |
| Scene or region | Until the entities of the file are destroyed |
| Spawned prefab | Until the world is destroyed. The world copies the buffer once, at the first spawn |

- Systems read the elements as a `Span` and keep no pointer to them after they finish.
- A system can assign another array of the **same entity** or an empty one. A door can thus contain the materials of its broken state and switch to them.
- **Never copy such an array to another entity**, because it can live longer than the buffer. Debug and Development check that an array belongs to a buffer of its entity.
- `Removed<T>` delivers these arrays empty, because their region may already be gone.

## Systems

A system is a free function. **Its parameters declare everything that affects scheduling.**

```cpp
void move_objects(
    ecs::Context& context,
    ecs::Query<Read<Velocity>, Write<Position>, Without<Frozen>> query
) {
    query.each([&](const Velocity& velocity, Position& position) {
        position.value += velocity.linear * context.delta_time;
    });
}

registry.add("move_objects"_sid, &move_objects, {.parallel = Parallel::Chunks});
```

| Access word | Meaning |
| --- | --- |
| `Read<T>`, `Write<T>` | Component of the processed entity |
| `Optional<Read<T>>`, `Optional<Write<T>>` | May be missing, passed as a pointer |
| `With<T>`, `Without<T>`, `Changed<T>` | Filter only |
| `ReadAny<T>`, `WriteAny<T>` | Component of any entity |
| `ReadWorld<T>`, `WriteWorld<T>` | World data |
| `Send<M>`, `Receive<M>` | [Messages](#messages) |
| `Removed<T>` | Last values of [removed components](#structural-changes) |

- **Access through the query needs a declaration**, otherwise the code does not compile. The schedule therefore always matches the code.
- **Name long or shared queries**, such as `using MovingObjects = ecs::Query<Read<Velocity>, Write<Position>>;`. Share one only between systems that need all of its access, because unused access prevents systems from overlapping.
- `query.each` calls a function per entity. Arguments follow the order of the words, and an `Entity` may come first. `query.chunks()` gives the plain arrays, for example for SIMD.
- `query.find` and `query.edit` reach components of any entity, `query.read_data` and `query.write_data` world data.
- A system without words for the processed entity runs once.
- `Context` contains the time step, tick number, scratch memory, [commands](#structural-changes) and shared engine services. Services must be safe to use from several threads. `Context` gives no direct access to entities or world data.
- Systems keep no state in globals or static variables, because several worlds can run at once. Use world data.
- Matching archetypes are remembered and updated when a new one appears.

### Parallelism

| `Parallel` | One job processes | Use |
| --- | --- | --- |
| `Single` | All entities | Managers, small systems |
| `Archetypes` | One archetype | Few, very different groups |
| `Chunks` | Several chunks, up to a number of entities | Default |
| `Entities` | A few entities | Expensive work per entity, such as decisions of enemies |

**The same function works at every level**, because its query covers only the share of its job. `grain` sets the number of entities per job. `WriteAny`, `WriteWorld` and `Removed` require `Single`, and so does `ReadAny` of a component that the system also writes.

## Order

Three YAML lists define which systems of a world run, and in which order:

```yaml
world: game
logic:                     # Once per frame, before the ticks
  - { name: enemy_think, parallel: Entities, grain: 8 }
  - apply_damage
  - sync
tick:                      # Fixed steps, 0 to 4 times per frame
  - move_objects
frame:                     # Once per frame, after all ticks
  - update_camera
  - extract_render
```

**Systems behave as if they ran in this order.** Those that do not conflict overlap, which follows from their declared access. Nobody writes dependencies by hand. Two systems conflict if both access the same data and at least one writes it.

- [`runtime`](runtime.md#system-lists) explains when each list runs and what belongs in it. The files can also contain [groups](runtime.md#system-groups).
- An entry can override level and `grain`.
- `sync` applies structural changes and has exclusive access to the world.
- Different worlds use different lists, such as `game`, `edit` and `preview`.

`ecs` can run a list one system after another, which suffices for tests and small tools. `runtime` translates it into a [job graph](jobs.md#world-graphs).

## Structural changes

Systems never create or destroy entities directly. They record commands, which the next `sync` applies:

```cpp
ecs::Commands& commands = context.commands();

const ecs::Entity spark = commands.create();       // Usable in further commands
commands.add(spark, Lifetime{2.0f});
commands.destroy(enemy);
commands.instantiate(crate_prefab, transforms);    // One copy per transform
```

Commands are applied in the order of systems and chunks, regardless of the number of threads. A new entity is visible to queries after `sync`. `add` replaces the value of a component that already exists.

A second form of `instantiate` creates one copy with a given value and returns its first entity for further commands. Games usually spawn prefabs through [`world::spawn`](world.md#spawning), which adds region and permanent ID.

Systems without a later `sync` in their list can still record commands. `World::sync` applies them between lists.

`Context::contains` and `Context::find_group` look up any entity while systems run. They do not see recorded commands.

**Removal.** Some components refer to objects elsewhere, such as a render instance or physics body. If registered with `track_removal`, `sync` keeps their last values in a list. Each reader has its own position in it, so nothing is lost when several ticks run in one frame. Readers declare `Removed<T>` and call `query.each_removed<T>`.

### Inactive worlds

In an [inactive world](runtime.md#api), only systems with `SystemOptions::runs_inactive` run. Use it for readers of `Removed<T>` that free objects elsewhere, such as in the renderer. All other systems keep their position and continue from there when the world is active again.

## Changes

`Changed<T>` selects what was written since the system last ran.

| Tracking | Precision | Cost |
| --- | --- | --- |
| Default | Whole chunk | One version number per chunk and component |
| `track_changes` | Single entity | 4 bytes per entity and component |

Tracked components are passed as `Mut<T>`, so looking at a value does not count as a change:

```cpp
query.each([](const Velocity& velocity, Mut<Transform> transform) {
    if (!velocity.is_zero()) {
        transform.edit().position += velocity.linear;
    }
});
```

A plain reference such as `Transform&` also works, but marks every visited entity as changed.

Version numbers need no clearing and work for any number of readers. They wrap after 2^32 system runs, so data that nobody wrote for days may be reported as changed once more. Track only components with many idle entities and an interested reader, such as transforms for [rendering](render.md#scene-and-frame-packet).

## Messages

A message is sent to an entity and processed by ordinary systems at their place in the list.

```cpp
struct Damage { f32 amount; };

void fire_bullets(ecs::Context& context, ecs::Query<Read<Bullet>, Send<Damage>> query) {
    query.each([&](const Bullet& bullet) {
        if (bullet.hit) {
            query.send(bullet.target, Damage{10.0f});
        }
    });
}

void apply_damage(
    ecs::Context& context,
    ecs::Query<Receive<Damage>, Write<Health>, Optional<Read<Armor>>> query
) {
    query.each([](const Damage& damage, Health& health, const Armor* armor) {
        health.value -= reduce(damage.amount, armor);
    });
}
```

`each` runs once per message with the components of its target. Messages are grouped by target chunk first, so receivers run in parallel without locks.

| Case | Behavior |
| --- | --- |
| Order | **Not guaranteed**, also not for one target |
| Several receiving systems | Each sees every message once |
| Sent after the receiver ran | Processed the next time it runs, never lost |
| Target destroyed or without the components | Nothing happens |
| No receiver in this world | Discarded |
| No target | Sent with `send_to_world`, received by a `Single` system without component words |

- Results must not depend on the order. If two shots can kill the same enemy, compare the time of the shots.
- Messages live in pages from a pool that can grow. A page returns to it after the last receiver has read it.
- Messages of a type with no receiver in the definition are not stored.
- Physics, VFX events and scripts can use the same messages.

Reading a component is cheaper than sending thousands of messages each frame. Delays are timers in components.

## Registry

```cpp
void register_gameplay(ecs::Registry& registry) {
    registry.add_component<Health>();
    registry.add_component<Transform>({.track_changes = true});
    registry.add_component<MeshRenderer>({.companions = {component<RenderInstance>()}});
    registry.add_world_data<Gravity>();
    registry.add_message<Damage>();
    registry.add("apply_damage"_sid, &apply_damage, {.parallel = Parallel::Chunks});
}
```

- `Registry` is a [service](di.md). The engine and [plugins](plugin.md) fill it during initialization.
- Names are the identity. Every registered type has a constant `NAME`. The [schema compiler](schema.md#components) writes the full schema name, and handwritten types state theirs. Duplicates are an error.
- `add_companion` adds a companion to a component of another module, such as `DrawTransform` to `Parent`.
- Component numbers are valid only while the program runs and are never saved.
- Creating the first `WorldDefinition` freezes the registry. New components and systems need a restart.

`create_definition` resolves a list, checks the access rules and derives which systems can overlap. It reports all errors together, such as unknown systems or `WriteAny` in a parallel system.

### Exclusive systems

A system registered with `SystemOptions::exclusive` receives the whole `World`, as at `sync`. No other system of this world runs meanwhile. Structural changes are still recorded as commands.

[Scripts](scripting.md#execution) need this, because their native functions can touch any part of the world. Use it only for work that cannot declare its access, and keep it short. Other worlds, rendering and background work continue.

## World

```cpp
ecs::World world(definition, {.allocator = pages, .max_entities = 262144});

const ecs::Entity enemy = world.create(group);
world.add(enemy, Health{100.0f});
const Health* health = world.find<Health>(enemy);
world.send(enemy, Damage{10.0f});
Gravity& gravity = world.get_data<Gravity>();
world.destroy(enemy);
```

- A world contains entities, chunks, world data and messages. It knows no threads.
- `find` gives read access. `edit` returns a mutable component and marks it as changed.
- **These functions are allowed only while no other system runs**, for example while loading, at `sync`, in [exclusive systems](#exclusive-systems) and in tests. Debug and Development check this.
- **World data** is one object per type, such as gravity or an inventory manager. It is created and destroyed with the world.
- Tools and scripts use the same operations with a component ID and raw memory. The schema describes the fields.
- Destroying a world frees everything at once without visiting entities.

### Loading regions

Large groups are prepared in the background and attached as whole chunks.

| Step | Where | Work |
| --- | --- | --- |
| `begin_batch` | At `sync` | Reserve entities and empty chunks |
| `fill` | Background tasks | Copy components, fill in asset and entity references, point read-only arrays to their buffer |
| `commit` | At `sync` | Attach the chunks and update the entity table |

```cpp
ecs::EntityBatch batch = world.begin_batch({.blocks = blocks, .group = region_group});
batch.fill(block_index, asset_handles);            // Background, blocks in parallel
world.commit(batch, 8'192);                        // Later syncs, until it returns true
```

- Entities have their final IDs from the start, so references need only one pass. They do not exist for others before `commit`.
- 10,000 entities with 128 bytes are about 85 chunks. The systems that react to them can cost more, so `world` limits how much it commits per frame. `commit` stops after the chunk that reaches the limit.
- `cancel` returns the chunks and entities that were not attached.
- **`destroy_group` unloads a region** by releasing its chunks. Entities that should survive must be in another group. `set_group` moves them and is never called automatically. `world` keeps [roaming objects](world.md#roaming-objects) outside region groups from the start.

Operations on many entities, such as `destroy`, `add`, `remove` and `send`, accept spans. Neighbors in a chunk are changed together, so pass entities in the order of their chunks, as `ChunkView::get_entities` returns them. Any other order works but is slower.

### Editing

The editor changes single entities at the start of a frame, before any system runs. This also works while the world is paused, because `frame` keeps running.

- Changed values are written in place, so the entity keeps its ID.
- Added and removed components change the entity directly.
- Entities of a changed prefab are created again.

In edit mode, the scene document is the source of these changes. In play mode, they affect only the running world and are lost when it stops.

## Failures

| Problem | Result |
| --- | --- |
| `max_entities` reached | `create` returns null and logs an error. `begin_batch` returns `OutOfCapacity` |
| No memory for chunks | `create` returns null and logs an error. `begin_batch` returns `OutOfMemory`. For component changes, commands and messages it is fatal, because the simulation cannot continue |
| Block with a wrong size or unknown component | `begin_batch` returns `InvalidArgument` |
| Reference out of range | `fill` returns `CorruptData`, and the batch must be cancelled. Fatal for prefabs |
| Invalid list or access | `create_definition` fails with all errors |
| Direct change while systems run | Programming error, checked in Debug and Development |
| Component, message or world data not registered | Programming error with its name |

## Memory and threading

The entity table has a fixed size, so lookups are safe from several threads. Chunks and message pages come from a [page allocator](memory.md#pages-and-virtual-memory) with a budget and pages of 16 KiB, aligned to 64 bytes. Steady frames reuse them and allocate nothing from the heap. Query results, commands and message lists use memory of the world or scratch.

Several worlds can run at the same time. One world is used either by its running systems or exclusively by its owner.

## Delivery

1. Registry, storage, queries and serial execution.
2. Commands, change tracking, removal lists and messages.
3. Batches and groups, together with `world` and compiled scenes.
4. Job graph adapter in `runtime`.

Steps 1 and 2 need only `core` and `di`, so they can start before M07.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Archetypes in chunks | Fast processing and bulk loading. Adding components is expensive | Sparse sets change components cheaply but iterate slower over several of them |
| Free functions with declared access | Little code, and the schedule cannot be wrong. Template errors can be long | System classes need more code. Separate declarations can be forgotten |
| Ordered lists | Order is visible in one place, and conflicts are always resolved. Parallel execution follows from access | Dependencies by hand allow more freedom but cause missing or contradictory entries |
| Parallel level apart from code | Tuning without changing the system | A fixed level per function is simpler but needs rewriting |
| Messages without order | Cheap grouping and parallel receivers. No exact replays | A fixed order needs sorting for every receiver |
| Version numbers for changes | Several readers and ticks without clearing. More memory than flags | Flags need one place that clears them |
| Entity groups | Regions unload without searching. Some chunks stay partly empty | Lists of entities per region save chunks but destroy one by one |
| Only weak references | Lifetime is always explicit | Strong references keep entities alive for reasons that are hard to find |
| Exclusive systems | Scripts can call anything without declaring it. All cores but one wait within this world | Declared access for each native function allows overlap but complicates every function |
| No callbacks | Work happens at known places and can run in parallel | Callbacks react at once but run at unexpected times |

## References

- [ECS in Practice: The Case Board of Alan Wake 2](https://gdcvault.com/play/1034295/ECS-in-Practice-The-Case)
