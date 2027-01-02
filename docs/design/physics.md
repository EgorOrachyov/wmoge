# Physics

[Architecture](../architecture.md#runtime-layers) · [Simulation](simulation.md#physics) · [ECS](ecs.md) · [Jobs](jobs.md#third-party-adapters) · [Asset](asset.md) · [World](world.md) · [Plugins](plugin.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`physics` moves bodies and characters and answers questions such as "what does this ray hit". It is an L3 runtime module under `engine/code/runtime/physics/` with the namespace `wmoge::physics`. It depends on `core`, `di`, `math`, `debug_draw`, `debug_ui`, `jobs`, `asset` and `schema`.

| Concern | Owner |
| --- | --- |
| Contract, handles, commands, queries, asset types | `physics` |
| Calculation with [Jolt](https://github.com/jrouwe/JoltPhysics) | Plugin `plugins/physics/physics_jolt/`. Jolt types never leave it |
| Cooking of shapes | Development part of the same plugin |
| Components and systems | [`simulation`](simulation.md#physics) |
| Vaulting and climbing | [Gameplay plugin](#vaulting-and-climbing) |

| First version | Later | Not planned |
| --- | --- | --- |
| Static, moving and dynamic bodies | Breakable objects | Vehicles |
| Triggers, ray casts, sweeps, overlaps | Ropes and chains | Fluids |
| Characters | Cloth and hair | Physics on the GPU |
| Joints, ragdolls | Buoyancy | Identical results on different machines |

`physics` knows nothing about ECS. A sample or test can use it without a world.

## Objects and handles

`PhysicsSystem` is a service that creates scenes. Each world with physics has one `PhysicsScene`.

| Handle | Object |
| --- | --- |
| `PhysicsSceneHandle` | Scene |
| `BodyHandle` | Body or trigger |
| `JointHandle` | Connection of two bodies |
| `CharacterHandle` | Character |
| `RagdollHandle` | All bodies and joints of a ragdoll |
| `QueryHandle` | [Asynchronous query](#asynchronous-queries) |

- **Every object has a handle.** Creating one returns it at once, from any thread. The object exists when the command is applied.
- A handle is reused only after the removal of its object was applied. Never use it after requesting the removal.
- Commands with an outdated handle do nothing. Debug and Development log a warning.

## Commands

**All changes are commands.** Nothing else changes a scene.

```cpp
physics::CommandWriter& commands = scene.get_writer(context.get_worker_index());

const Result<BodyHandle> body = commands.create_body(desc);
WG_TRY(body.status());
WG_TRY(commands.add_impulse(body.value(), impulse));
WG_TRY(commands.set_target(lift, transform));
WG_TRY(commands.remove_body(old_body));
```

- Each worker has its own writer, as in the [frame packet](render.md#scene-and-frame-packet). Jobs write at the same time without locks.
- `apply` runs in one system: removals, additions, then changes. Bodies are added to Jolt in batches.
- **Impulses add up.** All other values can be set once per object between two calls of `apply`, because writers have no order. Debug and Development check this.
- An impulse changes the velocity when it is applied, so it counts exactly once for any number of ticks.

## Phases

While Jolt calculates a step, no other thread may read or change its bodies. The place in the [frame](simulation.md#order-of-a-frame) therefore decides what is allowed:

| Phase | Access |
| --- | --- |
| Systems in `logic` and `frame` | Any number of jobs run queries, read results and write commands |
| `wmoge.physics_sync` | One system applies commands |
| `wmoge.physics` in `tick` | Only physics |
| `wmoge.hit_shapes` | One system moves the [hit shapes](#hit-shapes-and-ragdolls) |
| `wmoge.physics_queries` | Parallel jobs answer asynchronous queries |

The ECS enforces this without locks. Systems that only query or write commands declare `ReadWorld<PhysicsWorld>`, and those that change the scene declare `WriteWorld<PhysicsWorld>`. `PhysicsWorld` is the world data that refers to the scene, as with [debug draw](debug-draw.md#threads).

Background tasks never access a scene.

## Components

[`simulation`](simulation.md#components) adds these components. Their exact fields are settled with the implementation.

| Component | Purpose | Written by |
| --- | --- | --- |
| [`PhysicsBody`](#bodies) | Shape, motion, layer and mass | Scene |
| [`PhysicsTrigger`](#messages) | Area that reports who enters and leaves | Scene |
| [`PhysicsJoint`](#joints) | Connection to another entity | Scene |
| [`CharacterController`](#characters) | Size and limits of a character | Scene, crouching by logic |
| [`HitShapes`](#hit-shapes-and-ragdolls) | `PhysicsSkeleton` of a character | Scene |
| `CharacterMovement` | Wanted velocity and mode | Logic, or animation during [root motion](animation.md#root-motion) |
| `JointMotor` | Target of a motor, such as an open door | Logic |
| `BodyState` | Velocity and whether the body sleeps | Physics |
| `CharacterState` | Ground and real velocity | Physics |
| `RagdollPose` | Pose of a dead body, saved | Physics |

- Targets of lifts, impulses and teleports are [commands](#commands), not components.
- Handles are in [companion components](ecs.md#storage), which scenes and saves never contain.

## Bodies

```text
component PhysicsBody {
    shape:   ref<PhysicsShape>;
    motion:  BodyMotion = Static;
    layer:   string_id = "Static";
    mass:    f32 [unit("kg")];         // Zero: from the volume and density
    is_fast: bool;                     // Small, fast objects do not pass through walls
}
```

| Motion | Moved by | Use |
| --- | --- | --- |
| `Static` | Nothing | Level |
| `Moving` | Target from logic. Pushes others and is never pushed | Lifts, heavy gates |
| `Dynamic` | Forces and contacts | Props, doors, drawers |

- **Physics owns the `Transform` of every moving and dynamic body in a running world.** Logic reads it, and changes it only through commands. All these bodies are [interpolated](simulation.md#positions-for-drawing), so a character on a lift does not shake against it.
- A target can be set at any time. With several ticks in a frame, each covers an equal part of the way. Without a tick, the body waits for the next one.
- `teleport` is a command. The new position is visible in the same frame, and the drawn object does not slide. Queries see it after the command was applied.
- Static bodies have no `DrawTransform`. `wmoge.physics_sync` adds it to the others, so the level costs no interpolation.
- An object marked [`static`](world.md) in the scene can only have a static body. Cooking checks this.
- A body at rest sleeps and costs almost nothing. Removing its neighbor does not wake it. A command does.

### Children

After a tick, the `Transform` of an entity with a [`Parent`](world.md) is right only in the next frame. Therefore:

- **An entity with a `Parent` cannot have a dynamic body or a character.** Cooking reports this. Use a joint instead.
- Triggers and moving bodies on children are allowed and follow one frame late.

### Scale

| Body | Allowed scale |
| --- | --- |
| Static | Any, including mirrored |
| Moving, dynamic | Positive, fixed after spawning |
| Spheres, capsules, characters | The same on all axes |
| Compounds with rotated parts | The same on all axes |

Cooking reports other values. An object spawned with one gets no body, and the log contains an error.

## Shapes and surfaces

| Asset | Extension | Contents |
| --- | --- | --- |
| `PhysicsShape` | `.wgshape` | One or more shapes with their surfaces |
| `PhysicsSurface` | `.wgsurface` | Friction, bounciness, density, surface type such as wood |
| `PhysicsSkeleton` | `.wgphysskeleton` | [Hit shapes and ragdoll](#hit-shapes-and-ragdolls) of a character |

| Shape | Use |
| --- | --- |
| Box, sphere, capsule, cylinder | Props, triggers, hit shapes |
| Convex hull | Dynamic props |
| Compound | Furniture of several parts |
| Triangle mesh | Level. Never for dynamic bodies |

- **Collision is an asset of its own.** It can be imported from the same source file as the [`Mesh`](render-geometry.md#mesh), which contains only data for rendering.
- Shapes are calculated while cooking, never in the game. The result belongs to Jolt and its version, which are part of the cache key. Changing the library means cooking again, not editing content.
- A triangle mesh has one surface per material slot of the source. Footsteps, impacts and bullet [decals](render-lighting.md#decals) read the surface type from hits.

## Layers

```yaml
# physics/layers.yaml
layers:
  - { name: Static }
  - { name: Moving,           touches: [Static] }
  - { name: Dynamic,          touches: [Static, Moving, Dynamic] }
  - { name: Character,        touches: [Static, Moving, Dynamic, Character] }
  - { name: CharacterBlocker, touches: [Character] }
  - { name: HitShape }
  - { name: Trigger,          touches: [Character] }
  - { name: Debris,           touches: [Static, Moving] }
```

- These are the defaults. A project can add layers, up to 32 in total. A pair needs to be stated only once.
- **`HitShape` touches nothing.** Only queries see it.
- `CharacterBlocker` is for invisible walls and ramps on stairs. Bullets, sight and the camera ignore it.
- **Doors use the layer `Moving`**, although they are dynamic bodies. They then stop the [camera](#camera), and small props do not.
- `Debris` never blocks characters.

As with [input](input.md#files), a development module reads YAML and Shipping reads a cooked file.

## Queries

| Query | Question | Results |
| --- | --- | --- |
| `cast_ray` | What is on this line? | Closest, all, or only whether there is one |
| `sweep` | How far can this shape move? | The same |
| `overlap` | What is in this area? | All |

```cpp
if (const auto hit = scene.cast_ray(ray, 20.0f, {.layers = visible, .ignore = self})) {
    // hit->body, user_data, position, normal, distance, surface, part
}
const auto found = scene.overlap(sphere, center, filter, results);   // Span of the caller
```

- Systems call them in parallel and without allocation. `found` also says whether the span was too small.
- `user_data` is a 64-bit value stored with each body. `simulation` uses it for the entity.
- Queries see the state of the last `apply` and the last tick.

### Asynchronous queries

```cpp
const Result<QueryHandle> query = commands.request_ray(ray, 20.0f, filter);
WG_TRY(query.status());

// Next frame, with the stored handle
if (const auto* result = scene.find_result(m_query)) { ... }
```

| | Direct | Asynchronous |
| --- | --- | --- |
| Result | At once | Next frame |
| Use | Code that must decide now | Scripts, sight of enemies, sound behind walls |

1. Systems collect requests in the writer of their worker. Rays, sweeps and overlaps all work this way.
2. `wmoge.physics_queries` answers them together in parallel jobs, after the ticks and hit shapes. They see the newest positions.
3. Results stay until the end of the next `logic`. A pause in between therefore loses nothing.

A [script](scripting.md) waits for its result and continues in the next frame.

## Characters

**The player and all enemies use the same capsule.** It is based on `CharacterVirtual` of Jolt, which moves by queries instead of forces.

```text
component CharacterController {
    radius:       f32 = 0.3  [unit("m")];
    height:       f32 = 1.8  [unit("m")];
    crouch_height: f32 = 1.2 [unit("m")];
    step_height:  f32 = 0.35 [unit("m")];
    max_slope:    f32 = 0.785 [unit("rad")];   // 45°
    push_force:   f32 = 100  [unit("N")];
    is_crouching: bool       [save];
}
```

- Logic writes the wanted velocity into `CharacterMovement`. Every tick adds gravity, slides along walls, climbs steps and keeps contact with the ground.
- The result is the component `CharacterState`: on the ground, surface, ground normal, real velocity. Animation uses the real velocity, so feet stop at a wall.
- Standing up fails while there is no room.
- Characters block each other. A body inside the capsule makes them visible to triggers and queries.
- There is no jump. Other ways to move are [marked in the level](#vaulting-and-climbing).

| Mode | Behavior |
| --- | --- |
| `Walk` | As above |
| `Traverse` | Follows a path given by logic, without gravity and sliding |
| `Disabled` | Does nothing, for example after death or while knocked down |

### Vaulting and climbing

Designers place a `TraversalMarker` at a window, ledge or gap. Its types are `Vault`, `ClimbUp`, `DropDown` and `Squeeze`. Markers and their logic belong to the plugin `plugins/gameplay/traversal/`, because every game has other rules.

1. Logic finds the closest marker that the character faces.
2. It checks that the capsule fits at the other end.
3. The character follows the path in the mode `Traverse`, first with a curve over time, later with the movement of the animation.
4. It returns to `Walk` at a free place.

Enemies use the same markers, and navigation can use them as links.

### Camera

`simulation::find_camera_position` sweeps a sphere of 0.2 m from the shoulder to the wanted position. Only the layers `Static` and `Moving` stop it. The camera moves closer at once and returns slowly. Shoulder side, distance and aiming belong to the game.

## Joints

| Joint | Use |
| --- | --- |
| `Fixed`, `Point`, `Distance` | Connected props, lamps on a chain |
| `Hinge` | Doors, cupboards |
| `Slider` | Drawers |

All have limits and friction. `Hinge` and `Slider` also have an optional motor.

- **Doors are dynamic bodies on a hinge.** The player can push them, and objects can block them. Connected bodies do not touch each other, so a door does not rub against its frame. Limits of zero lock a door. Enemies and scripts open it with `JointMotor`.
- Joints with limits for each direction exist only inside [ragdolls](#hit-shapes-and-ragdolls).

## Messages

Physics reports events as [messages](ecs.md#messages), which logic handles in the next frame.

| Message | Sent to | Contents |
| --- | --- | --- |
| `TriggerEntered`, `TriggerLeft` | Trigger | Other entity |
| `Impact` | Both bodies | Other entity, position, normal, speed, both surfaces |

- A trigger stops nothing. It reacts to the layers that its own layer touches.
- An object that falls asleep inside stays inside. One that is destroyed sends `TriggerLeft`.
- `Impact` is sent above `min_impact_speed`, for [sounds](audio.md#components) and damage.
- There is no message for lasting contact. Use an overlap query.

## Hit shapes and ragdolls

A `PhysicsSkeleton` has about 15 shapes attached to bones, with masses and joint limits. **The same shapes serve both purposes.**

| State | Behavior |
| --- | --- |
| Alive | The shapes follow the [pose](simulation.md#animation-and-hit-shapes). Only queries see them, and a hit names the part, such as the head |
| Dead or knocked down | The shapes become a ragdoll that starts with the speed of the animation. Motors in its joints follow the animation [at first](animation.md#hits-and-falling) |
| At rest | The ragdoll sleeps |

- Ragdolls never block characters.
- If more than `max_active_ragdolls` move, the oldest dead one freezes in its pose. If all are alive, no further character can be knocked down.
- [Animation](animation.md#hits-and-falling) describes reactions to hits and getting up.

## Loading and saving

- Bodies follow their entities. The [limit per frame](world.md) for adding entities of a region therefore also limits the work of physics.
- **No tick runs before the bodies of new entities exist**, so nothing falls through the floor. This is why `wmoge.physics_sync` also runs in `frame`: paused and loading worlds have no `logic`.
- Bodies loaded with a region start asleep. Spawned ones start awake.
- Below `kill_height`, objects are destroyed with a warning. Persistent objects and characters return to the last place where they rested or stood.

| Saved for [persistent objects](world.md#persistent-objects) | Not saved |
| --- | --- |
| Position, also of doors and drawers | Velocity, contacts |
| Pose of a dead body, about 300 bytes | A moving ragdoll. Its pose at that moment is saved |
| Crouching | `Traverse`. The character returns at the start of its path |

If there is no room to stand after loading, the character starts crouched.

## Debugging

The panel `Physics` shows times, limits with their current use, and these views. They draw near the camera with [debug draw](debug-draw.md).

| View | Shows |
| --- | --- |
| Shapes | Color by motion, pale when asleep |
| Queries | Rays and sweeps, hit or miss |
| Characters | Capsule, ground, wanted and real velocity |
| Joints, contacts | Axes, limits, points, normals |

Shipping contains none of this.

## Settings

```text
struct PhysicsSettings [settings("physics")] {
    max_bodies:              u32 = 8192;
    max_joints:              u32 = 1024;
    max_characters:          u32 = 32;
    max_active_ragdolls:     u32 = 8;
    max_queries_per_frame:   u32 = 1024;
    gravity:                 f32 = 9.81 [unit("m/s²")];
    min_impact_speed:        f32 = 1.0  [unit("m/s")];
    kill_height:             f32 = -200 [unit("m")];
}
```

Bodies of hit shapes and ragdolls count toward `max_bodies`. Limits change after a restart.

## Failures

| Problem | Result |
| --- | --- |
| Limit reached | `OutOfCapacity`, and the log names the setting. The game continues |
| Shape is missing or damaged | No body. One error with the name of the asset |
| Invalid number in a command | The command is ignored with an error |
| Unknown layer, more than 32 layers | Startup fails, with file and name |
| No physics plugin in the program | Startup fails, if the world has physics systems |

## Memory and threading

- Jolt accepts functions for all its allocations. The plugin connects them to the [memory system](memory.md), and memory for a step is reserved at startup.
- Storage for objects, commands, requests and results is reserved as well. A steady tick should allocate nothing from the heap. **Measure this first**, because Jolt does not promise it.
- Steps run on the workers of the engine through [`NestedJobGroup`](jobs.md#third-party-adapters). Jolt creates no threads.
- Shapes stay loaded until the removal of their bodies was applied, which [delayed release](asset.md#lifetime-and-memory) ensures.
- Creating and destroying scenes belongs to the main thread between frames.

## Tests

Tests run without a window and with the real plugin.

- Handles, and commands from many threads
- Direct and asynchronous queries, also across a pause
- Steps, slopes, crouching and lifts
- Triggers and impulses at 30, 60 and 144 FPS
- Heap allocations of a steady tick

## Delivery

| Milestone | Contents |
| --- | --- |
| M10 | Plugin, handles, commands, shapes, queries, components, triggers, characters, joints, debug views |
| M10, after [poses and skinned meshes](animation.md#delivery) | Hit shapes and ragdolls |
| M10 | Plugin for vaulting and climbing |

Everything up to triggers needs no renderer and can start earlier.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Jolt | Used in large games, MIT license, no exceptions, works with our jobs | Box3D has a clean C API but is an alpha release. PhysX is a much larger SDK |
| Thin contract in front of one library | Game code stays free of Jolt. Another library would still mean work | Using Jolt directly is shorter but spreads its types through the engine |
| Commands for all changes | Any thread can write, and physics changes at known points. Effects are visible after `apply` | Direct calls need locks and a fixed order |
| Access by phase | Reading needs no locks and no copy of the scene | A second copy allows reading during a tick but doubles memory and work |
| Two kinds of queries | Simple code stays simple, and many rays run together. Asynchronous results are one frame old | Only direct queries block scripts. Only asynchronous ones complicate every check |
| Physics owns all moving bodies | One rule, and lifts do not shake. Doors react up to one tick later | Logic moving doors needs two kinds of interpolation |
| One kind of character | One behavior to tune. Costs more per enemy | Bodies moved by forces are cheaper but less exact |
| Triggers as a component of their own | Mass and motion mean nothing for them, and their purpose is visible in the scene | A switch on `PhysicsBody` saves a component but leaves fields without effect |
| Movement separate from the controller | Logic writes it every frame, so the settings do not count as [changed](ecs.md#changes) | One component is shorter but looks changed in every frame |
| Physical doors | Fit slow and tense play. Need tuning | Animated doors are easier but pass through objects or stop |
| Separate shape asset | Invisible collision can be simpler than the mesh, and `physics` does not depend on `render` | A shape inside `Mesh` is shorter to set up but ties both modules together |
| No dynamic children | Avoids two owners of one position | Detaching at runtime surprises the level designer |
| Ragdolls for the dead and knocked down | Characters can fall and get up. Needs room checks | Physical reactions of single limbs need blending for each bone and come later |

## References

- [Jolt Physics: architecture and API](https://jrouwe.github.io/JoltPhysics/)
- [Architecting Jolt Physics for Horizon Forbidden West](https://gdcvault.com/play/1027560/Architecting-Jolt-Physics-for-Horizon)
- [Box3D](https://github.com/erincatto/box3d)
