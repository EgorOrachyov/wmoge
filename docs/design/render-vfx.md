# Render VFX

[Render](render.md) · [Materials](render-materials.md) · [Lighting](render-lighting.md) · [Shaders](shaders.md#graph-shaders)

**Status** — Approved design. See [decisions](#decisions).

A VFX effect is a **simulation in compute shaders**. The GPU spawns, updates and kills particles. Materials only define how they look. VFX is part of the `render` module. Its implementation can follow later, but the contract is fixed now.

| Concern | Owner |
| --- | --- |
| Particle memory and running effects | `RenderScene` |
| Running the simulation and drawing | `Renderer` |
| Starting, moving and stopping effects | `simulation`, through the [frame packet](render.md#scene-and-frame-packet) |
| Graphs, preview, cooking | `vfx_tools` |

## Effect

```text
enum VfxGeometry : u8 { Billboard, StretchedBillboard, Mesh }
enum VfxSpace    : u8 { World, Local }
enum VfxSource   : u8 { Rate, ParentDeath, ParentEvent }

asset VfxEffect {
    bounds:        Aabb;                         // Set by the author
    parameters:    array<VfxParameter>;          // At most 16 Vec4
    emitters:      array<VfxEmitter>;
}

struct VfxEmitter {
    name:          string_id;
    source:        VfxSource = Rate;
    parent:        string_id;                    // For child emitters
    children:      u32 = 1;                      // Per event
    max_particles: u32 = 256;
    max_lifetime:  f32 = 5.0;
    spawn_rate:    f32;
    bursts:        array<VfxBurst>;
    space:         VfxSpace = World;
    geometry:      VfxGeometry = Billboard;
    mesh:          ref<Mesh>;
    material:      ref<MaterialInstance> [required];
    sorted:        bool = false;
    soft_distance: f32 = 0.2 [unit("m")];        // Fades near surfaces
}
```

Each emitter has two graphs. The engine's shader calls them and handles all memory:

```hlsl
struct VfxResult { bool alive; bool event; };

void      vfx_spawn (inout Particle particle, VfxInput input);
VfxResult vfx_update(inout Particle particle, VfxInput input);
```

`VfxInput` contains time, emitter transform, parameters, wind and a random number. **Every particle has the same 64 bytes:** position, velocity, age, lifetime, size, rotation, color and one free `Vec4`.

## Instances

```cpp
struct VfxInstanceDesc {
    Handle<VfxEffect>        effect;
    Affine3                  transform;
    Span<const VfxParameter> parameters;
    VfxFlags                 flags;              // Active, AutoRemove, SimulateOffscreen
};
```

An instance is a running effect in a scene, like a mesh instance. The packet starts, moves, changes and stops instances. After a stop, existing particles finish their life. `AutoRemove` suits sparks and impacts that nobody tracks.

## Simulation

The first renderer of a frame that draws the scene simulates, [once per frame](render.md#scene-and-frame-packet). It runs before culling. Collisions, which follow later, read the depth of the previous frame.

1. **Count.** The CPU calculates new particles from time, rate and bursts.
2. **Spawn.** Take free slots and run the spawn graph.
3. **Update.** Run the update graph. Return the slots of dead particles and write events.
4. **Children.** Repeat steps 2 and 3 for child emitters, whose counts come from the events.
5. **Arguments.** Write the particle counts into indirect draw commands.

**Child particles.** An emitter can spawn from the death or an event of particles in a parent emitter of the same effect. An event contains position, velocity, color and a random number. Children start in the same frame. Allow at most four levels and reject cycles while cooking. All emitters of a level run in parallel.

**Drawing.** Skip emitters outside the view. Opaque particles are drawn with the G-buffer, transparent ones are [sorted](render-geometry.md#culling) with other transparent objects. Within an emitter, sort on the GPU if `sorted` is set.

- **Lit particles calculate light per vertex**, not per pixel, because smoke covers large areas with many layers.
- Their material must be marked with [`particles`](render-materials.md#material).
- Transparent particles write the [reactive mask](render-post.md#antialiasing-and-upscaling), so TAA does not smear them.

## Memory and lifetime

- All particles share one pool of fixed size. Each running emitter gets a range of `max_particles` slots with lists of used and free ones.
- If the pool has no room, a new effect does not start and a warning is logged. If a range or the event buffer is full, new particles are dropped.
- The shader kills particles older than `max_lifetime`. The CPU therefore knows when a stopped effect is empty: after the longest chain of lifetimes. It then frees the ranges without reading from the GPU.
- Effects outside the main view pause and continue where they stopped, unless `SimulateOffscreen` is set.

```text
struct VfxSettings [settings("vfx")] {
    max_particles: u32 = 262144;                 // About 17 MB
    max_emitters:  u32 = 2048;
    max_events:    u32 = 16384;
    max_readbacks: u32 = 256;                    // Per frame
    quality:       Quality = High [user];        // Scales the spawn rate
}
```

## Events for the game

A graph can send an event to the CPU, for example to start an animation, sound or script when particles touch something.

```cpp
struct VfxGameEvent {
    VfxHandle instance;
    StringId  event;
    Vec3      position, velocity;
    f32       value;
};
```

- The queue has a fixed size. Events beyond it are dropped and counted.
- They arrive two to three frames later through a [readback](rhi.md#memory) and may refer to an instance that has ended.
- Use them for reactions, not for exact gameplay. Damage and hits come from physics.

## Later

Collision with depth, ribbons, particles that emit light or write fog, large smoke at half resolution, and batching all instances of one graph into a single dispatch.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Simulation only on the GPU | Many particles at low cost. Gameplay cannot rely on them | A CPU path as well doubles every feature |
| Part of `render` | Simulation needs depth and view, drawing needs sorting. No interface between modules | A separate module is easier to replace but needs a narrow contract with the renderer |
| Fixed particle format | One pool and simple shaders. Only one free value | Formats per effect are flexible but need generated layouts and separate pools |
| Fixed ranges | No moving of data. Rarely full ranges waste memory | A shared list uses memory better but mixes all effects |
| Lifetime limit | The CPU frees memory without readback. Authors must state it | Reading counters back is late and adds synchronization |
