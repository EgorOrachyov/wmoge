# Debug draw

[Architecture](../architecture.md#runtime-layers) · [Debug UI](debug-ui.md) · [Simulation](simulation.md#collecting-for-rendering) · [Runtime](runtime.md#shared-data) · [Render](render.md#debug-draw) · [ECS](ecs.md)

**Status** — The module and its use in `runtime` are implemented. Copying and drawing wait for `simulation` and `render`. See [decisions](#decisions).

## Scope and dependencies

`debug_draw` shows lines, simple shapes and text at positions in a world, such as the vision cone of an enemy or a collision shape. It is one small L1 runtime module under `engine/code/runtime/debug_draw/` with the namespace `wmoge::debug_draw`. It depends only on `core` and `math`, so physics, animation and navigation can draw without knowing ECS or `render`.

| Concern | Owner |
| --- | --- |
| Drawing functions and storage of shapes | `debug_draw` |
| Removing old shapes | [`runtime`](runtime.md#system-lists) |
| Copying shapes into the frame packet | [`simulation`](simulation.md#collecting-for-rendering) |
| Passes and shader | [`render`](render.md#debug-draw) |
| Switches such as `SHOW_VISION` | [Tweakables](debug-ui.md#tweakables) of the module that draws |

## Drawing

Each world has one `DebugDraw` as world data.

```cpp
WG_TWEAKABLE(bool, SHOW_VISION, false);

using VisionQuery = ecs::Query<Read<Transform>, Read<Vision>, ReadWorld<debug_draw::DebugDraw>>;

void draw_enemy_vision(ecs::Context& context, VisionQuery query) {
    if (SHOW_VISION) {
        const debug_draw::DebugDraw& draw = query.read_data<debug_draw::DebugDraw>();
        query.each([&](const Transform& transform, const Vision& vision) {
            draw.cone(transform.position, get_forward(transform), vision.range, vision.angle, {.color = YELLOW, .fill = true});
            draw.text(transform.position, "alert {}", vision.alert_level);
        });
    }
}
```

| Group | Functions |
| --- | --- |
| Lines | `line`, `arrow`, `polyline`, `circle` |
| Shapes | `box` for an `Aabb` or a rotated box, `sphere`, `capsule`, `cylinder`, `cone`, `frustum` |
| Markers | `point`, `axes`, `grid`, `text` |

| Member of `DrawStyle` | Default | Meaning |
| --- | --- | --- |
| `color` | White | `ColorSrgb8` with transparency |
| `width` | 1.5 | Width of lines in pixels, the same at every distance |
| `fill` | `false` | Adds transparent surfaces to closed shapes |
| `depth` | `Dimmed` | `Dimmed` shows hidden parts faintly, `Tested` hides them, `Always` ignores walls |
| `duration` | 0 | Seconds of world time to stay visible, such as for a bullet hit |
| `is_pixel_size` | `false` | Sizes are pixels on the screen, measured from the start of a line or the center of a shape. For markers and [gizmos](#gizmos) |

- Positions are in world space. Text is ASCII with at most 63 characters and is formatted and copied at once.
- `cone` starts at its tip and takes the whole opening angle. `frustum` takes a camera matrix and a largest distance, because cameras usually have no far plane.
- The renderer knows five kinds: box, sphere, hemisphere, cylinder and circle. Each has a transform and a relative size of one end, so a cone is a cylinder and a frustum is a box. Capsules, arrows, axes and grids consist of several parts.
- `is_pixel_size` works for lines, axes and single shapes. Debug asserts for arrows, polylines, capsules and grids.
- Shapes of physics show the exact `Transform`. The mesh can differ slightly, because its position is [interpolated](simulation.md#positions-for-drawing).

### Lifetime

**A shape without a duration stays until its system list runs again.** Physics shapes would otherwise flicker in frames without a tick, and everything would vanish while the world is paused.

`runtime` calls these functions of `DebugDraw`:

| Call | When | Effect |
| --- | --- | --- |
| `begin_frame(world_time)` | In `begin_frame`, before the [panels](debug-ui.md#panels) | Removes the shapes of panels and those whose duration has ended |
| `begin_list(list)` | Before each run of a [list](runtime.md#system-lists), so also before each tick | Removes the shapes that the previous run added, except those with a remaining duration |
| `end_list(list)` | After each run | Later shapes no longer belong to the list |

Shapes drawn between frames appear in the next frame.

## Threads

**All drawing functions can be called from any number of frame jobs at the same time.**

- `DebugDraw` has one fixed array for each kind of shape. A call claims its place with one atomic counter and writes only there. There are no locks and no allocation.
- If an array is full, further shapes are dropped and counted. The panel of the worlds shows a warning.
- Drawing functions are `const`, so systems declare `ReadWorld<DebugDraw>` and still run in parallel. The system that copies the shapes declares `WriteWorld<DebugDraw>`. **The ECS therefore never runs drawing and copying at the same time.**
- `begin_list` runs while no system runs.
- Shapes have no fixed order. This matters only for overlapping transparent surfaces.

| Caller | Allowed |
| --- | --- |
| Systems and frame jobs, including callbacks of physics inside them | Yes, in parallel |
| Main thread between frames, panels of the debug UI | Yes |
| Background tasks, audio and file threads | No. They run across frames and could write during the copy or after the world is gone. They return their result, and a system draws it |

Debug asserts when a background task draws, through the same [execution context](debug-ui.md#tweakables) as for tweakables.

## Into the frame packet

1. Systems add shapes to `DebugDraw`.
2. The system `collect_debug_draw` in [`wmoge.render_collect`](simulation.md#collecting-for-rendering) copies all visible shapes into the [frame packet](render.md#scene-and-frame-packet).
3. The next frame [draws them](render.md#debug-draw) from the packet, together with the objects of the same simulation, while simulation fills the other packet.

- **The packet is complete on its own.** It holds positions, colors, styles and finished text, without pointers into the world. Rendering never touches `DebugDraw`.
- The renderer adds [shapes of its own](render-deferred.md#shapes), such as the lights it really uses, from a second `DebugDraw`.
- Shapes that stay visible are copied into every packet.
- The memory of the packet lives until the end of the next frame. If the world is destroyed, its waiting packet is [discarded](runtime.md#shared-data).
- Unlike changes of the scene, shapes can be skipped without loss, for example while the window is minimized.

## Memory

| Per world | Limit | Size |
| --- | --- | --- |
| Lines | 65,536 | About 2.8 MiB |
| Shapes | 16,384 | About 1.1 MiB |
| Texts | 1,024 | About 100 KiB |

`RuntimeWorldDesc::has_debug_draw` reserves these arrays with the world. Worlds without rendering leave it off, reserve nothing and ignore all calls. Packets use frame scratch memory for the shapes in use only. Nothing is allocated from the heap during a frame.

## Shipping

**`DebugDraw` is an empty type in Shipping, and its functions do nothing.** This is an exception to the [guards of the debug UI](debug-ui.md#scope-and-dependencies). Drawing happens inside systems, and `DebugDraw` is part of the declared access of a system, so guards would clutter both.

- Put calls into `if (SHOW_VISION)`. The tweakable is a constant in Shipping, so the compiler also removes the calculations.
- Without the condition, a few calculations may remain, but nothing can appear on the screen.
- `collect_debug_draw`, the arrays of the packet and the passes are inside `#if WG_ENABLE_NON_RETAIL`. The system stays registered with an empty function, because system lists are the same in every build.

## Gizmos

| Kind | Solution |
| --- | --- |
| Showing the axes of an object | `draw.axes(transform, size)` |
| Handles that move, rotate or scale an object | Part of the editor in M09. They draw with `debug_draw` and `is_pixel_size`, and add picking, snapping and undo |

`debug_draw` never handles the mouse.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | `DebugDraw`, shapes, styles, thread safety | M08 |
| 2 | `begin_list` in `runtime`, copying in `simulation` | M08 |
| 3 | [Passes and shader](render.md#debug-draw) | M08 |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Copy into the packet | Rendering needs no access to the world and may run in another frame and thread. Costs a copy of up to a few MiB in the worst case | Drawing directly from `DebugDraw` needs a second copy of it and rules for shapes that stay |
| Fixed arrays with an atomic counter | Works from any frame job without knowing workers. Many threads share one counter, which is fast enough for debugging | Memory per worker avoids sharing but ties the module to `jobs` |
| Shapes stay until the list runs again | No flicker without a tick or while paused | Removing them every frame is simpler but flickers |
| One object per world | Shapes appear only in views of their world | One global object mixes game, editor and previews |
| Own module | Low layers can draw. No dependency on DI or the menu | Inside `debug_ui`, every user would also depend on `platform` |
| Empty type in Shipping | Systems keep one signature without guards | Guards around every call are stricter but hard to read |
