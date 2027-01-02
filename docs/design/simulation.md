# Simulation

[Architecture](../architecture.md#runtime-pipeline) · [Runtime](runtime.md) · [ECS](ecs.md) · [World](world.md) · [Render](render.md#scene-and-frame-packet) · [Input](input.md) · [Physics](physics.md) · [Animation](animation.md) · [Audio](audio.md) · [Scripting](scripting.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`simulation` contains **what** the engine provides in a world: built-in components and the systems that connect worlds with rendering, physics, animation and audio. It is an L4 runtime module under `engine/runtime/simulation/` with the namespace `wmoge::simulation`. It depends on `core`, `di`, `math`, `debug_draw`, `runtime`, `world`, `ecs` and the L3 modules it connects.

| Concern | Owner |
| --- | --- |
| When systems run, steps of time | [`runtime`](runtime.md) |
| `Transform`, `Parent`, regions, spawning | [`world`](world.md) |
| Physics, animation, audio, input and rendering themselves | Their L3 modules, which [know nothing about ECS](../architecture.md#runtime-layers) |
| Enemies, doors, weapons, rules of the game | Game code and plugins |

[Input](input.md), [physics](physics.md), [animation](animation.md), [audio](audio.md) and [scripting](scripting.md) have their own designs. This document fixes only their place in the frame and the contract with game code.

## Order of a frame

```yaml
# frame/worlds/game.yaml
world: game
logic:
  - group: wmoge.begin_logic      # Lifetime
  - read_player_input             # Game systems have no prefix
  - group: wmoge.scripts          # Alone, from script_api
  - enemy_think
  - open_doors
  - group: wmoge.animation_logic  # States, time, wanted movement
  - sync
  - group: wmoge.transforms       # Positions of children
  - group: wmoge.physics_sync     # Apply commands
tick:
  - group: wmoge.begin_tick       # Remember previous positions
  - group: wmoge.physics
frame:
  - group: wmoge.physics_sync     # While paused or loading, otherwise nothing is left to do
  - group: wmoge.interpolation
  - update_camera
  - group: wmoge.poses            # Blend trees and IK
  - group: wmoge.attachments      # Objects in hands, then all children
  - group: wmoge.hit_shapes
  - group: wmoge.physics_queries  # Answer asynchronous queries
  - group: wmoge.audio            # Rooms, occlusion, send commands
  - group: wmoge.render_collect
```

- Game systems belong before `wmoge.animation_logic`, so animation and physics react in the same frame.
- Groups of modules that a game does not use are left out.
- The edit world runs `wmoge.transforms` and `wmoge.begin_tick` in its `frame` list, because it has no logic and no ticks. Objects are then drawn where they are. Instead of `wmoge.physics`, it runs `wmoge.physics_edit`, which moves bodies to the `Transform` changed by the editor.
- The engine supplies the kinds `game`, `headless`, `edit` and `preview` in `frame/worlds/`. `simulation::register_types` adds the components and systems.

## Components

| Component | Fields | Milestone |
| --- | --- | --- |
| `Lifetime` | Remaining seconds. The entity is destroyed at zero | M07 |
| `DrawTransform` | [Previous and drawn position](#positions-for-drawing) | M07 |
| `Camera` | Field of view and near distance. There is no far distance, because [depth is infinite](render.md) | M08 |
| `MeshRenderer` | Mesh, [changed materials](#materials), visible, casts shadows, receives decals, name of the light group of its emission | M08 |
| `Light` | Fields of [`LightDesc`](render-lighting.md#lights). [What is baked](render-gi.md#light-groups) and the name of its light group. Fog follows with its effect | M08 |
| `PostProcessVolume` | [Settings for an area](#post-process-volumes) | M08 |
| `Decal`, `FakeLight`, `Flare` | Fields of the matching [render](render-lighting.md#decals) descriptor. The scale of the entity is the size of a decal. Simulation stores the place of a decal on its `target` when either is first drawn or the decal itself is moved. From then on, it follows the target. A decal whose target does not exist is not drawn | M08 |
| [`ProbeVolume`](render-gi.md#probe-volumes), [`ReflectionProbe`](render-lighting.md#reflections) | Box of a room. Cooking adds the baked light | M08 |
| `FogVolume` | Fields of the matching render descriptor | M08, with the effect |

- Handles of the renderer or physics are in separate [companion components](ecs.md#storage). Scenes and saves never contain them.
- Components for [physics](physics.md#components), [animation](animation.md#components) and [audio](audio.md#components) are in their designs. VFX effects follow with theirs.

### Materials

Each slot of a [mesh](render-geometry.md#mesh) has a default material. `MeshRenderer` lists only the slots that differ, by name, in a [read-only array](schema.md#read-only-arrays). It is empty for most objects:

```yaml
wmoge.simulation.MeshRenderer:
  mesh: meshes/props/door.wgmesh
  materials:
    - { slot: glass, material: materials/glass_broken.wgmatinst }
```

Extraction combines both and passes one material per slot to `render`. There is no fixed limit. To change materials while the game runs, switch to [another array of the same entity](ecs.md#read-only-arrays).

### Cameras

A scene can contain any number of cameras. **Exactly one is active per world**, and only that one is drawn.

- The world data `ActiveCamera` names the entity. Game code sets it, for example to change to a fixed camera in a corridor.
- Inactive cameras cost nothing for rendering.
- Changing the camera [drops the history](render.md#renderer) of the renderer, so the old image leaves no traces. Blending between two cameras is game code that moves a third one.
- Without a valid active camera, the world is not drawn, and the log contains one warning.

Several views of one world, such as split screen or a security monitor, need an extension later.

### Post-process volumes

A scene can contain areas with their own [image settings](render-post.md), such as a dark cellar with a fixed exposure.

```text
component PostProcessVolume {
    size:           Vec3 [unit("m")];          // Box around the entity
    is_global:      bool = false;              // Applies everywhere, without a box
    priority:       i32;
    blend_distance: f32 = 1.0 [unit("m"), min(0)];
    overrides:      PostProcessFlags;          // Exposure, Bloom, DepthOfField, ...
    settings:       wmoge.render.PostProcessSettings;
}
```

- The system `blend_post_process` in `wmoge.render_collect` starts with `WorldLook` and applies all volumes that contain the active camera, in order of `priority`. Within `blend_distance` of the border, it mixes numbers by distance.
- **A volume overrides only the marked groups.** The others keep the value of the volumes below.
- Switches and other values that cannot be mixed change in the middle of the border. Two color tables are mixed by the renderer. Depth of field appears by opening the aperture.
- The result is the world data `CameraLook`. Systems between `blend_post_process` and `collect_camera` can change it, for example to focus on a monster.

The [environment](render-atmosphere.md#environment) is world data. Game code changes it, for example for the weather. `mix_environments` blends two kinds of weather.

## Game UI

Game systems select interactable items, write values into [models](ui.md#models) and expose visibility and stable anchor IDs. During extraction, supply each [UI context](ui.md#packet-ownership) with copied transforms and local offsets for world and projected widgets. Identify the corresponding scene, view and frame. The camera stays in the scene packet. Remove anchors when an entity or region unloads. Commands run in [`update_ui`](ui.md#order), when no system of the world runs. Neither UI nor rendering borrows live ECS data.

## Input

Input reaches a world once per frame, before `logic`. Each press of a button is therefore seen exactly once, regardless of the number of ticks.

The program calls `simulation::set_input(world, input)`, which copies the values of all [actions](input.md#actions) into the world data `WorldInput`. A system of the game turns them into data on the player:

```cpp
void read_player_input(
    ecs::Context& context,
    ecs::Query<ReadWorld<WorldInput>, Write<PlayerInput>, With<Player>> query
);
```

```text
component PlayerInput {
    move:     Vec2;
    aim:      Vec3;    // Direction in which the player looks
    held:     u32;     // One bit per action
    pressed:  u32;     // Only in the frame of the press
}
```

- **Input is data on the entity of the player.** Logic does not know whether it comes from a device, a test or later the network.
- Only one world receives input, such as the game but not a preview. In all others, every action is at rest. When the input moves to another world, the program calls `clear_input` for the old one.
- Tests fill `WorldInput` without any device. Systems never use the `InputSystem` itself.
- Systems send a message to let the gamepad [vibrate](input.md#vibration).
- Presses while the world is paused are dropped, so nobody jumps when the game continues.
- The game defines this component, because actions differ. The one above is an example.

## Physics

**Logic never moves a physics body directly.** It states what it wants, and the ticks carry it out. [Physics](physics.md) describes bodies, characters and queries.

| Logic wants | Contract | With 0 or 2 ticks in a frame |
| --- | --- | --- |
| Walk | Wanted velocity. Stays until it changes | Every tick uses it |
| Push | Impulse, a [command](physics.md#commands) | Changes the velocity once, when the command is applied |
| Move a lift | Target position | Physics moves the body there, so it pushes objects correctly. Several ticks share the way, and without one the body waits |
| Open a door | Motor of its [joint](physics.md#joints) | Every tick uses it |
| Teleport | Command | Visible in the same frame, without interpolation |

- Physics sends messages in the other direction, such as "entered trigger". Logic handles them **in the next frame**.
- Logic can cast rays at any time, because physics does not run then. [Asynchronous queries](physics.md#asynchronous-queries) return their result in the next frame.
- Every `Transform` has one owner. Physics writes those of its moving bodies, including doors and lifts, and of its characters. Logic writes all others. In the edit world, the editor writes all of them.

## Animation and hit shapes

| Step | List | Work |
| --- | --- | --- |
| 1 | `logic` | Advance states and time, find the wanted movement. Cheap |
| 2 | `tick` | Physics moves the capsule of the character |
| 3 | `frame` | Calculate blend trees and IK **once**, at the final position |
| 4 | `frame` | Copy about 15 bones into hit shapes, such as a sphere for the head and capsules for the limbs |

- **Logic and ray casts use only the hit shapes**, never bones or meshes. The shapes are one frame old, much like the image at which the player aims. [Ragdolls](physics.md#hit-shapes-and-ragdolls) use the same shapes.
- Poses and hit shapes work without a renderer, so a headless world has them too.
- [Animation](animation.md) describes graphs, root motion and events.

## Positions for drawing

At 144 FPS, some frames have no tick. An object moved by physics would stand still in them and appear to stutter. Its drawn position therefore lies between the last two ticks:

```text
component DrawTransform {
    previous:      Transform;    // Before the last tick
    value:         Transform;    // For camera, sound and rendering
    is_continuous: bool;         // False until the next tick after spawning or teleporting
}
```

- **`Transform` always holds the exact position.** Interpolation never changes the game.
- Only bodies moved by physics and children with a `Parent` have a `DrawTransform`. A child takes its drawn position from its parent. `wmoge.attachments` does this after the poses, so objects [attached to bones](animation.md#attachments) are placed exactly.
- Doors and lifts are bodies and are interpolated too. A character on a lift therefore does not shake against it.
- Objects without a body that logic moves change every frame and need no interpolation.
- New and teleported objects start with both positions equal, so they do not slide across the room. Use `simulation::teleport` to move an object without a body at once, and the [command](physics.md#bodies) for one with a body.
- The drawn position of a child is always right. Its `Transform` follows a parent that moved in a tick with the next `wmoge.transforms`.
- Interpolation shows objects up to one tick late.

## Collecting for rendering

The systems of `wmoge.render_collect` run at the end of `frame`. They are ordinary systems, so they run in parallel and their access is checked.

1. Find new, [changed](ecs.md#changes) and [removed](ecs.md#structural-changes) objects.
2. Write them, the active camera and the blended post-process settings into the [frame packet](render.md#scene-and-frame-packet). It is reached through world data. `collect_debug_draw` also copies the shapes of [debug draw](debug-draw.md#into-the-frame-packet).
3. Rendering [applies the packet in the next frame](runtime.md#frame).

| World data | Set by | Content |
| --- | --- | --- |
| `WorldScene` | Application, before the first frame | The render scene that the systems fill. Without one, they do nothing |
| `ActiveCamera` | Game code | [Camera entity](#cameras) and a mark for cuts |
| `WorldLook` | Game code | Sky, color and brightness of each [light group](render-gi.md#light-groups) and the post-process settings outside of all [volumes](#post-process-volumes) |
| `CameraLook` | `blend_post_process` | Post-process settings at the position of the camera |
| `ScreenEffects` | Game code | Active [screen effects](render-post.md#screen-effects) with their strength and parameters |

- Each world with rendering has its own render scene. A headless world leaves out the group.
- **Destroy a world before its render scene.**
- **An inactive world still reports removed objects.** Systems registered with [`runs_inactive`](ecs.md#inactive-worlds) still run there, so regions can unload and free their meshes. Other changes wait until the world is active again.
- If a packet is full, objects keep what was last sent. They are compared again in the next frames until everything has arrived.
- The strongest directional light is the sun. Others of this type are ignored.
- An object uses `DrawTransform` if it has one, otherwise `Transform`.
- [Static objects](world.md#static-objects) are written once with the flag `Static` and cost nothing afterwards.

## Rules for game code

1. **Multiply by the time step.** Logic never assumes 1/60 s.
2. **Input is data on the entity of the player.**
3. **No global player.** Systems visit all entities with the player component, even if there is only one.
4. **Logic never reads the camera or drawing data**, such as `DrawTransform` or bones. It uses the direction in the input and the hit shapes.
5. **Random numbers come from a [seed](math.md#random-numbers) in the world**, never from a global generator.
6. **The state of the game is in components and world data with schemas**, not in static variables. [Saves](save.md) need this as well.

### Multiplayer and replays

Both are out of scope, and nothing is implemented for them. The rules above keep some kinds possible:

| Kind | Possible later |
| --- | --- |
| A server decides and sends the state to its clients | Yes. Clients need no identical results, and movement in fixed ticks allows a client to move its own player at once |
| Replay that records the state | Yes |
| All computers calculate the same from the inputs | No. Needs exact repetition |
| Replay that records only inputs | No, for the same reason |

A server would still need networking, sending of marked fields, correction of clients, and game scripts written for several players.

## Failures

| Problem | Result |
| --- | --- |
| No valid active camera | The world is not drawn. One warning |
| Changed material for a slot that the mesh does not have | Cooking fails. At runtime it is ignored with a warning |
| Render scene full | [As in `render`](render.md#failures). The object stays in the world but is not drawn |

## Delivery

| Milestone | Contents |
| --- | --- |
| M07 | `Lifetime`, positions of children, `DrawTransform` with interpolation, their groups |
| M08 | Cameras, meshes, lights, collecting for rendering, `WorldInput`. Post-process volumes, decals and other render components follow with [their effect](render.md#delivery) |
| M10 | [Physics](physics.md#delivery), [animation](animation.md#delivery), hit shapes and [audio](audio.md#delivery). [Scripts](scripting.md#delivery) come from `script_api` |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Logic only states wishes to physics | Works with any number of ticks and keeps bodies stable. Reactions arrive one frame later | Moving bodies directly is shorter but makes them pass through walls and depends on the frame rate |
| Poses once per frame | Blend trees and IK are expensive and run at the final position | Poses in every tick double the cost at 30 FPS |
| Separate hit shapes | Cheap to update and to hit. Must be set up per character | Rays against meshes or all bones are precise but slow |
| Separate drawn position | Logic and saves see only exact values. Costs memory for moving objects | Changing `Transform` for drawing mixes both and needs restoring |
| Collecting as systems | Parallel, checked and visible in the list | A separate frame job needs its own access to every world |
| Objects store only changed materials | Most objects need none, and there is no limit. Each mesh needs default materials | Listing all materials in every object repeats them and breaks when the mesh gets a slot |
| One active camera | Simple and enough for the game | A list of views needs a renderer, target and budget for each |
| Post-process volumes | Rooms set their look in the scene, without code. Overlaps need a priority | Changing settings from scripts is flexible but hides them from the level designer |
| Input as data | Easy to test and independent of its source | Reading devices in systems ties logic to one local player |
