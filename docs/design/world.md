# World

[Architecture](../architecture.md#worlds-and-scenes) · [ECS](ecs.md) · [Asset](asset.md) · [Schema](schema.md) · [Saves](save.md) · [HLOD](render-lod.md#hlod)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`world` turns scene and prefab files into running worlds. It loads and unloads parts of a scene, spawns prefabs and remembers the state of selected objects. It is an L4 runtime module under `engine/runtime/world/` with the namespace `wmoge::world`. It depends on `core`, `di`, `math`, `ecs`, `jobs`, `asset`, `schema`, `serialization` and `save`.

| Term | File | Meaning |
| --- | --- | --- |
| **World** | — | A running copy with entities and its own clock |
| **Scene** | `.wgscene` | A whole level: settings, list of regions, objects that are always loaded |
| **Region** | `.wgregion` | Part of a scene that loads and unloads on its own, such as a room |
| **Prefab** | `.wgprefab` | Reusable group of nodes |
| **Node** | — | One object in these files. It becomes an entity |

| Concern | Owner |
| --- | --- |
| Entities, systems, messages | [`ecs`](ecs.md) |
| When systems run, steps of time | [`runtime`](runtime.md) |
| Built-in components except `Transform` and `Parent`, transform updates, link to rendering | [`simulation`](simulation.md) |
| Editable documents, compiler for scenes and prefabs | Development module `scene_tools` |
| Save file, autosaves | [`save`](save.md) |
| Quest progress and facts | Game plugin |
| Component `Script`, script state | [`script_api`, `scripting`](scripting.md) |

`world` works without rendering, physics and scripts.

## Worlds

```cpp
const WorldHandle world = worlds.create({.definition = game_definition, .scene = hospital});
worlds.set_paused(world, true);
worlds.set_time_scale(world, 0.5f);
worlds.destroy(world);
```

- `WorldManager` is a service and owns any number of worlds, such as game, editor, preview, baking and headless worlds. They share assets, workers and devices, but no entities.
- Programs with a frame graph create worlds through [`Runtime`](runtime.md#api), which also prepares their job graphs.
- The clock divides the time of each frame into [simulation steps](runtime.md#time) and keeps the rest.
- Each world has one scene, one [`WorldDefinition`](ecs.md#order) and its own clock with pause and speed.
- `create` returns at once. The world is ready when the scene file and all regions marked `load: Start` are active. If one of them fails, the world has failed. `get_status` keeps this first result.
- **`WorldManager::update` runs once per frame before `AssetSystem::update`** and after all systems. It applies late commands first, because they can refer to prefabs that the asset system would release, and then loads, adds and unloads regions.
- `destroy` cancels loading and waits for background work of this world before it releases memory.
- **Objects are never moved to another world.** To change the scene, the game creates a new world. Whatever should survive, such as facts, is kept by its owner.
- Playing in the editor compiles the open documents into a separate world, so the edited scene stays unchanged.

Create, destroy and change worlds on the main thread between frames.

## Scenes and regions

**One region is one file**, one [entity group](ecs.md#storage) and one [asset group](asset.md#lifetime-and-memory). Authors divide a scene by hand, usually by room or floor. Several people can then work on different regions.

```yaml
# scenes/hospital/scene.wgscene
light_groups: [ward_lamps, exit_signs]
regions:
  - { name: lobby,    file: scenes/hospital/lobby.wgregion, load: Start }
  - { name: basement, file: scenes/hospital/basement.wgregion }
nodes:
  - { id: 1, name: sun, components: { ... } }
```

Examples show only the data of an [asset file](asset.md#asset-files) and use paths where files store UUIDs.

- A small scene, such as a main menu, needs no regions.
- `light_groups` names up to 6 [groups of lamps](render-gi.md#light-groups) that the game can dim together.
- A region belongs to exactly one scene, because baked light and HLOD depend on it. Regions cannot contain regions. A region with [light or reflection probes](render-gi.md) must name its scene in the field `scene`.
- Regions may overlap. Content for one part of the story can be a separate region [placed over a room](#scripted-sequences).
- **An object needed by two regions belongs to the scene file.** This applies to a door between two rooms. If a scene always loads both rooms together, the door can also belong to one of them.
- Two rooms that share a wall each own their side of it.

### Scene folder

**A scene is a folder below `assets/scenes/`.** It holds all files that make up this scene, and nothing else. The scene file is always called `scene.wgscene`, so the folder gives the scene its name. Shared assets, such as meshes, materials, textures and prefabs, have [their own folders](asset.md#folder-layout), even if only one scene uses them.

```text
assets/
├── scenes/
│   ├── hospital/                     One scene
│   │   ├── scene.wgscene             Settings, list of regions, objects that are always loaded
│   │   ├── lobby.wgregion
│   │   ├── basement.wgregion
│   │   └── basement_anna.wgregion    Scripted sequence in the basement
│   └── ui/
│       └── main_menu/                Scenes can be grouped. A small scene has a folder too
│           └── scene.wgscene
├── materials/                        Shared assets
├── prefabs/
└── game.wgroots
```

| Belongs to a scene | Location |
| --- | --- |
| Scene file and regions | Scene folder |
| Later scene settings in own files, terrain and other data of open worlds | Scene folder |
| Assets that the editor creates only for this scene | Scene folder, once the editor can create them |
| Derived data, such as [baked light](render-gi.md#baking) and [HLOD](render-lod.md#hlod) | [Derived data cache](asset.md#derived-data-cache), never in the folder |

**Tools enforce this.** Each [asset type](asset.md#extensions) states where its files are allowed. Every scan of the project reports files in the wrong place, and cooking and packaging fail.

| `AssetPlacement` | Rule |
| --- | --- |
| `Shared` | Anywhere except below `assets/scenes/`. Default for all types |
| `Scene` | As `scene.wgscene` in a folder below `assets/scenes/`, not inside another scene |
| `ScenePart` | In a scene folder or its subfolders. Only files of the same scene can refer to it |

- **New kinds of scene data**, such as terrain, register their type as `ScenePart`.
- **Name:** roots files and code use the path below `assets/scenes/`, such as `hospital` or `ui/main_menu`. To rename a scene, rename the folder and update the [roots file](asset.md#packages) and code that uses the name.
- **Delete** the folder and its entry in the roots file to remove a scene. No shared asset is lost.

### Nodes

```yaml
nodes:
  - id: 17
    name: desk
    transform: { translation: [2, 0, 5] }
    static: true
    components:
      wmoge.simulation.MeshRenderer: { mesh: meshes/props/desk.wgmesh }
  - { id: 18, parent: 17, name: lamp, prefab: prefabs/props/lamp.wgprefab }
```

| Field | Meaning |
| --- | --- |
| `id` | `u64` above zero, unique in the file, never changed or reused |
| `parent` | ID of the parent node |
| `name` | For people only. Renaming breaks nothing |
| `transform` | Relative to the parent |
| `static` | [Never moves](#static-objects). Allows baked light, kept shadows and HLOD |
| `components` or `prefab` | Contents of the node. An `entity` field holds the ID of a node in the same file |
| `persistent` | [Keeps its state](#persistent-objects) |

The list is flat, so moving a node to another parent changes one line. Nodes can also carry settings for baking and editor-only use.

### Hierarchy

**Only moving objects have a parent at runtime.** The compiler calculates the final position of static nodes and removes their parent, so a room with thousands of static objects costs no transform updates.

- A child of a moving node also moves, even if marked `static`. The editor shows a warning.
- A moving child of a static node starts at its final position without a parent.
- Cooking fails if parents scale a rotated child unevenly, because a `Transform` cannot store the result.
- Moving children have a `Parent` and a local transform. A system in `simulation` calculates their world transform [after logic](simulation.md#order-of-a-frame).
- Destroying a parent destroys its children. The system `destroy_orphans` does this at the next `sync` after it, so list it behind the systems that destroy objects.
- `to_reference` and `to_entity` convert between entities and fields such as the one of `Parent`, for example to put a weapon into a hand.

### Static objects

**The compiler adds the empty component `Static` to each object that never moves.** Systems can find or skip these objects without comparing positions. Rendering passes the mark on, so a moving object does not draw the [shadows](render-lighting.md#shadows) of the room around it again.

- Only the compiler adds it. Children of moving nodes and objects spawned by the game do not get it.
- Static objects cannot be destroyed individually, only with their region. A crate that can break is therefore not `static`.
- Moving a static object is an error in the game. Debug and Development log a warning, and rendering treats the object as changed, so the image stays correct.

## Loading regions

```cpp
world.request_region("basement"_sid, RegionState::Ready, "door_12"_sid);
world.request_region("basement"_sid, RegionState::Active, "door_12"_sid);
world.release_region("basement"_sid, "door_12"_sid);
```

| State | Meaning |
| --- | --- |
| `Unloaded` | Not in memory |
| `Loading` | Assets load, and entities are prepared in the background |
| `Ready` | Everything is in memory, but no entity exists in the world yet |
| `Activating` | Entities are being added, a limited number in each frame |
| `Active` | All entities exist |
| `Failed` | An asset could not be loaded. The game decides what to do |

- **Game code or scripts decide when to load**, for example through doors and trigger volumes. Loading by distance may come later and use the same requests.
- **`Ready` is made for doors.** The slow work is done while the player approaches, so opening the door only adds the prepared entities.
- **Every request has a name.** Several requests for one region can exist at once. The highest requested state wins, and the region unloads when the last request is released. A door therefore cannot unload a room in which a sequence is still playing.
- Requesting again under the same name replaces the state. Requests are part of [save games](save.md).
- Only `Ready` and `Active` can be requested. Regions with `load: Start` are requested as `Active` under the name `start`, which the game can release as well.
- A region that goes back from `Active` to `Ready` destroys its entities and prepares new ones. Its assets stay loaded.
- A failed region stays `Failed` until all its requests are released. `format_failure` describes the cause.
- Systems send the world message `RegionRequest` instead. The state `Unloaded` releases the request. The system `apply_region_requests` must be part of the definition, and the request takes effect in the next `WorldManager::update`.

`world` uses [batches](ecs.md#loading-regions) and limits how many entities it adds per frame. A large region becomes active over several frames, so systems may see it partly. When all entities exist, it sends the world message `RegionActivated`. **Gameplay that needs the whole region waits for this message.** Unloading destroys the entity group in one step and then releases the assets.

[HLOD](render-lod.md#hlod) proxies belong to the scene and stay available while their region is not active. [Light probes](render-gi.md#baking) load with their region.

## Prefabs

A prefab uses the same node list and has **exactly one root**. Placing, attaching and destroying always refer to it.

```yaml
# prefabs/props/security_door.wgprefab
nodes:
  - id: 1
    name: door
    components:
      game.Door: { speed: 1.5, panel: 2, light: 3 }
  - { id: 2, parent: 1, name: panel, components: { ... } }
  - { id: 3, parent: 1, name: light, prefab: prefabs/props/lamp.wgprefab }
```

**The root knows its parts through `entity` fields**, here `panel` and `light`. There is no search for children by name.

### Instances and overrides

```yaml
- id: 40
  name: basement_door
  prefab: prefabs/props/security_door.wgprefab
  transform: { translation: [4, 0, 2] }
  overrides:
    - { node: [1], component: game.Door, set: { speed: 0.5 } }
    - { node: [3, 2], component: wmoge.simulation.PointLight, set: { intensity: 400 } }
```

`[3, 2]` is node 2 inside the prefab placed as node 3. IDs keep overrides valid when nodes are renamed. The editor shows names.

**An instance changes only values, never the structure.** Adding or removing components or nodes is an error.

| Case | Behavior |
| --- | --- |
| Value not overridden | Follows the prefab |
| Several overrides of one field | The outermost wins: region, outer prefab, inner prefab |
| Array | Replaced as a whole |
| Fields of a [script](scripting.md#script-component) | Each field on its own |
| Target no longer exists | The editor shows it and keeps the data. Cooking fails |
| Root transform, `static` | Set on the instance itself. The root node in the prefab file has neither |
| `persistent` of the root | The instance wins, otherwise the prefab decides |
| Other nodes as children | Allowed at the root only. They belong to the file that contains the instance |

Every field can be overridden for now. Hiding or locking fields of a prefab may come later.

- **Variants.** A prefab whose root is an instance of another prefab is a variant. It follows the same rules and needs no further concept.
- **Nesting.** Prefabs can contain prefabs. Cycles are rejected.
- **Unpack.** The editor can turn an instance into ordinary nodes with their current values. This cuts the link to the prefab.
- **Apply and revert.** The editor can move an override into the prefab or remove it.
- Changing a prefab in the editor [creates the entities of its instances again](ecs.md#editing).

### Placed and spawned

| | Placed in a file | Spawned by the game |
| --- | --- | --- |
| Example | Desk, lamp, door | Projectile, dropped item, reinforcements |
| Compiled as | Part of the region, flattened | Separate asset |
| Hierarchy | Only moving nodes | Complete |
| `static` | Used | Ignored |

One file can serve both. The separate asset is cooked only if a `ref<Prefab>` field or a roots file refers to it, or if an object is [roaming](#persistent-objects) or on demand. An instance that needs the separate form is cooked as a [derived asset](asset.md#derived-assets) if it has overrides or if only the instance is marked as persistent.

## Spawning

```cpp
const ecs::Entity enemy = world::spawn(context, spawner.prefab, {
    .transform      = transform,
    .same_region_as = spawner_entity,
});
context.commands().add(enemy, Health{50.0f});
```

`world::spawn` handles asset, region and permanent ID, then uses [`commands.instantiate`](ecs.md#structural-changes). It works in every system, including parallel ones. A second version takes many transforms.

- The root is returned at once and can be used in further commands. Adding a component that already exists replaces its value.
- All entities and values appear together at the next `sync`. No system sees a partly configured object, and there are no callbacks on creation.
- With `same_region_as`, the object unloads with the region of that entity. Otherwise it belongs to the scene. [Roaming](#persistent-objects) objects follow their own rule.
- The prefab must stay loaded while copies of it exist, because they use its assets. A `ref<Prefab>` field of a spawner ensures this, because it loads with the region. Prefabs that the game spawns elsewhere belong in an [asset group](asset.md#lifetime-and-memory).
- Spawners are components of the game. The engine has none.

There are no object pools, because ECS chunks are reused, and no limit per frame until measurements show the need. Thousands of sparks are [VFX particles](render-vfx.md), not prefabs.

## Persistent objects

By default, an object keeps nothing. When its region loads again, it starts as in the file. **An object that should remember its state must be marked, and so must each field that survives.**

```yaml
- { id: 40, name: basement_door,  prefab: prefabs/props/security_door.wgprefab, persistent: Fixed }
- { id: 71, name: basement_guard, prefab: prefabs/enemies/guard.wgprefab,       persistent: Roaming }
```

```text
component Door {
    open:  bool [save];
    speed: f32 = 1.5;
}
```

| Kind | Example | Belongs to |
| --- | --- | --- |
| Not marked | Wall, desk, grass | Its region |
| `Fixed` | Door, lever, chest | Its region |
| `Roaming` | Enemy, quest item | The region it is currently in |

- A prefab can mark its nodes, so every instance is marked. `Roaming` is allowed only at the root, because the whole object moves.
- A roaming object is an instance of a prefab without parent or added children. Its entities and those of the region refer to each other only through `object` fields.
- Marked objects in the scene file are always loaded, whatever their kind. This suits the player and companions.
- **The position of a persistent object that can move is saved automatically.** It is the only state that needs no mark.

### Object IDs

`ObjectId` is a permanent 128-bit [`PersistentId`](../coding-style.md#strings-and-identity). For placed objects, it is computed from the ID of the file and the path of node IDs, including nested prefabs. The compiler reports collisions.

- **At runtime, only persistent objects have an ID.** They carry the component `PersistentObject` and are listed in a table of the world. Props, trees and grass cost nothing. The editor knows the IDs of all nodes.
- `find_object(id)` returns the entity, or null while it is not loaded.
- A schema field of type [`object`](schema.md#language) refers to a persistent object in any region of the scene. Within one file, use the faster `entity`. Cooking fails if the target is not marked, and the editor offers to mark it.
- `spawn` creates an ID if the root of the prefab is persistent. IDs of its marked children are derived from it. The game can pass a fixed ID, for example for the player.

### World state

`WorldState` stores the marked data of persistent objects that are not loaded. It also remembers which objects were destroyed. The same data becomes the world section of a [save game](save.md#contents).

| Event | Result |
| --- | --- |
| Region unloads | Marked fields of its objects are stored |
| Region loads | Stored values are applied before the objects appear |
| Object is destroyed by the game | **It never returns** |
| Region loads for the first time | Objects start as in the file |

**Unloading stores an object, `destroy` is final.** A body that should remain is not destroyed. The guard has a field `dead` with `[save]` and returns as a body.

### Roaming objects

The compiler turns a roaming object into a spawn record with prefab, position and ID. Nobody places spawners for this by hand, and the editor shows the real object.

Each region can define its extent with one or more boxes:

```yaml
# scenes/hospital/basement.wgregion
bounds:
  - { min: [0, -4, 0], max: [30, 0, 20] }
```

- A roaming object changes its region when it leaves the bounds of its current one and enters those of another. Overlaps at doors therefore cause no switching back and forth. Outside all bounds, it keeps its region.
- A region without bounds gives its roaming objects to the region in which they stand.
- When its region unloads, the object is stored there and returns at the same place later.

For example, a guard follows the player from the basement to the lobby:

| Event | Result |
| --- | --- |
| Basement unloads | The guard stays, because it is in the lobby |
| Basement loads again | No second guard, because the world state knows the first |
| Lobby unloads | The guard is stored in the lobby |
| Guard is killed, and the game destroys it | It never returns |

Roaming entities are not part of the entity group of a region, so changing the region moves no data. Each keeps its own prefab assets loaded. Before a region becomes `Ready`, the prefabs of all objects stored in it are loaded.

The game must keep roaming objects out of regions that are not active, because there is no floor or navigation.

### On-demand objects

An **on-demand object** is listed in the scene file and known in the whole scene by its ID. It has no entities and loads no assets until the game places it. This suits main characters and quest items.

```yaml
# scenes/hospital/scene.wgscene
on_demand:
  - { id: 10, name: anna,         prefab: prefabs/npc/anna.wgprefab }
  - { id: 11, name: basement_key, prefab: prefabs/items/key.wgprefab }
```

| Function | Effect |
| --- | --- |
| `place_object(id, transform)` | Move the object there. Create it first if it is not in the world |
| `store_object(id)` | Remove it from the world but keep its state |
| `get_object_status(id)` | `Unknown`, `Stored`, `Loading`, `Loaded` or `Destroyed` |

- They have only an ID, a name, a prefab and overrides.
- On-demand objects are always persistent and roaming. The functions work for all roaming objects known to the world.
- `place_object` loads missing assets first, so the object may appear later. Wait for `Loaded` before using it. To avoid the wait, reference the prefab from the region that needs it.
- The objects belong to one scene. If a character appears in two scenes, both list it.

## Scripted sequences

Sequences need no special support. The content of a sequence is a region without bounds, placed over the room:

| Content | File |
| --- | --- |
| Room, furniture, doors | `basement.wgregion` |
| Triggers, markers, quest objects and the object that controls the sequence | `basement_anna.wgregion` |
| Main characters | `on_demand` list of the scene |

1. The game requests `basement_anna` as `Ready` when the player gets the key, and as `Active` when the door opens.
2. The controlling object requests both regions under its own name, places Anna and plays the sequence. It refers to Anna and the door through `object` fields.
3. At the end, it writes its facts and releases the regions. Anna stays in the basement or is stored.

A sequence is an in-game cinematic that has either not been played or is finished. [Saving is blocked](save.md#saving) while it plays. Cutscene assets with cameras and animation need their own design.

Regions placed over a room receive its baked light but do not change it. If the story changes a room heavily, for example by an explosion, build a second version of the whole region and load it instead.

## Compiled data

One compiler in `scene_tools` serves cooking and the editor.

1. Expand prefabs and apply overrides.
2. Calculate final transforms, remove the hierarchy of static nodes and add `Static` to them.
3. Remove editor-only data and the IDs of nodes that are not persistent.
4. Group components by archetype into blocks for the [ECS batch](ecs.md#loading-regions).
5. Put the elements of all [read-only arrays](schema.md#read-only-arrays) into one buffer per file. Equal arrays are stored once.
6. Write lists of persistent objects and spawn records.

**The buffer.** Components store the offset and count of their elements. Loading checks these, fills in the asset references once and turns each offset into an address while the entities are prepared. The buffer of a scene or region is released after its entities are destroyed. Spawned prefabs use a [copy owned by the world](ecs.md#read-only-arrays).

**Own editable form.** A component can look different in files than in memory. Its development module registers a `ComponentFormat`, which reads, compares and compiles it. The fields of a [script](scripting.md#script-component) need this.

Every scene, region and spawnable prefab becomes one [cooked asset](asset.md#cooked-data). References between entities are indices, and assets are listed once. A scene references its regions [on demand](asset.md#dependency-graph). Changing a prefab cooks all regions again that contain it, and their scene, which checks the `object` fields and the names of light groups and holds the bounds of its regions. Changing a name cooks nothing.

## Failures

| Problem | Result |
| --- | --- |
| Asset of a region missing or damaged | Region state `Failed` with the cause |
| Unknown region name | `NotFound` and an error in the log |
| `spawn` with a prefab that is not loaded | Null entity and an error. It never waits for the disk |
| `spawn` into a region that unloads before `sync`, or near an entity that is gone | Nothing is spawned |
| Component changed since the file was cooked | `VersionMismatch` and an error in the log |
| `ObjectId` already in use | Nothing is spawned, error in the log |
| Entity limit or memory exhausted | As in [`ecs`](ecs.md#failures) |
| `object` field with an unmarked target, unknown light group, invalid override, prefab cycle | Cooking fails |

Commands and messages for a null entity do nothing.

## Memory and threading

- Loading, preparing entities and encoding state run as [background tasks](jobs.md). Entities are added and removed only at `sync` or in `WorldManager::update`.
- Functions of the world itself belong to the main thread while no system runs. Systems request regions and objects through [world messages](ecs.md#messages) instead.
- `find_object` and `get_object_status` can be used by all systems in parallel.
- `WorldState` uses pages with a budget. Stored entries never change. A new state replaces the entry, so a running [save](save.md#saving) can read the old one safely.

## Delivery

1. `WorldManager`, scene files without regions, compiler for nodes and hierarchy.
2. Prefabs with overrides, `spawn`.
3. Regions with requests, background preparation and limited adding per frame.
4. Persistent objects, `WorldState`, roaming and on-demand objects.
5. Editing and play mode, together with the editor.

Later: loading by distance, automatic division into regions, locked prefab fields, prefab parameters.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| One region is one file | Simple to understand and to edit together. Authors divide the scene themselves | Independent streaming cells suit open worlds but need a tool that splits scenes |
| A scene is a folder below `assets/scenes/`, enforced by tools | Everything about a scene is in one place and can be moved or deleted together. New kinds of scene data have a clear location | Folders by file type mix the regions of all scenes. A rule without a check is soon broken |
| Scene file is always `scene.wgscene` | The name exists only once, so it cannot disagree with the folder. Tools must show the folder name | A file with the name of the scene is easier to recognize in editor tabs but must be renamed too. A bare `.wgscene` is hidden on Linux and macOS and has no extension |
| The game requests regions | Fits doors and corridors, and nothing loads behind walls. Needs triggers | Distance is automatic but loads rooms the player cannot reach |
| Named requests | Doors, sequences and scripts cannot disturb each other. Each must release its own | One state per region is shorter but the last caller wins |
| Only values can be overridden | A prefab change is always applied clearly. Different structure needs a variant | Structural overrides are flexible but conflict with later changes of the prefab |
| Overrides by node ID | Survive renaming. Harder to read in the file | Names are readable but break |
| Hierarchy only for moving nodes | Static scenes cost nothing. Static objects cannot be moved or destroyed later | A full hierarchy is flexible but updates thousands of transforms |
| Empty component for static objects | Works for meshes, lights and decals and costs no memory per object. Static and moving objects are stored in separate blocks | A flag in `MeshRenderer` covers only meshes. Detecting objects at rest causes work at the moment they start to move |
| Persistent only when marked | Clear cost and small saves. Authors must think of the mark | Saving everything is automatic but large and breaks easily with updates |
| Roaming objects belong to the region they are in | Enemies can follow the player, and nothing appears twice. Needs bounds | Persistent objects only in the scene file are simple but always loaded |
| No link to scripts | `world` stays small and works without scripting. Scripting keeps its own state | A hook for foreign state in `world` mixes both systems |
| New world for each scene | Nothing is left over from the old one. State must be carried explicitly | Moving entities between worlds needs remapping of every reference |
