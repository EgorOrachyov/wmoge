# Game UI

[Input](input.md#frame) · [Localization](localization.md) · [Text](text.md) · [Rendering](render.md#game-ui) · [Shaders](shaders.md#graph-shaders)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`ui` owns retained widgets, layout and placement for the game. It is an L3 runtime module under `engine/code/runtime/ui/` with the namespace `wmoge::ui`. It depends on `core`, `di`, `math`, `asset`, `input`, `localization` and `text`.

The module never queries ECS or submits GPU commands. Editor presentation and debug UI remain separate.

## Placement

| Mode | Example | Contract |
| --- | --- | --- |
| Screen | Inventory or HUD | Lay out in the viewport using a reference resolution, configurable scaling, DPI and safe area. |
| Projected | Button and pickup text above an item | Project a world point plus offset into the current viewport. Anchor a 2D widget there. Distance affects position while size stays constant in UI units. |
| World | Tutorial text beside a doorway | Transform a local UI plane into world space. Its dimensions are in meters. Perspective and orientation determine the apparent size and direction. |

For projected prompts, use the unjittered view and output viewport of the same frame as the item. Hide anchors behind the camera or outside the view. Gameplay supplies eligibility, range and line of sight. A prompt can disappear behind a wall without a GPU readback.

For world guides, support a fixed transform, facing the viewer or rotating about the up axis. The game can vary scale, visibility and orientation with player position. Default to scene depth testing with no depth writes. A wall can hide part of a guide. Keep glyphs in local plane coordinates so camera movement changes placement without rebuilding text.

## Authoring

Keep the initial widget set small for the survival horror demo. Start with panels, stack and grid layouts, text, images, buttons, sliders and progress bars. Compose inventory slots, pickup prompts, subtitles and health indicators from these primitives. A confirmation dialog is a modal panel with a message and buttons. Leave editor controls and general desktop window management outside game UI.

Author widget trees in YAML `.wgui` assets. Use reusable `.wguistyle` assets for themes and normal, focused, pressed and disabled states. Cooking validates widget IDs, references, bindings, commands and shader parameters.

```yaml
# assets/ui/pickup.wgui
type: wmoge.ui.Screen
id: 05e9eded-515b-40ff-bc53-70ad5c8a4485
version: 1
data:
  reference_size: [1920, 1080]
  style: 61980992-6ea7-4566-aa68-07c69e6affc5
  root:
    type: Text
    id: prompt
    anchor: BottomCenter
    message: hud.pickup
    bindings: [{ argument: item, source: pickup.name }]
    shader: 71968051-30f2-4ac7-a025-41e232f6efa0
    parameters: [{ name: intensity, value: 0.8 }]
```

```yaml
# assets/ui/tutorial.wguistyle
type: wmoge.ui.Style
id: 61980992-6ea7-4566-aa68-07c69e6affc5
version: 1
data:
  family: guide
  size: 24
  states:
    - { name: Normal, color: [1, 1, 1, 1] }
    - { name: Disabled, color: [1, 1, 1, 0.5] }
```

## Contexts and updates

```mermaid
flowchart LR
    Input[Events and actions] --> UI[UI context]
    Model[Game data and anchors] --> UI
    UI --> Messages[Localization and icons] --> Text[Text layout]
    Text --> Draw[UI packet per context]
    UI -->|owns| Draw
    Draw --> Render[Render and RDG]
    Scene[Optional scene packet] --> Render
```

- Each menu, HUD, split-screen view or preview can have an independent context with its own focus, viewport and model bindings. Cook trees into flat arrays with child ranges. Use typed handles and pooled instance storage. Keep live state separate from immutable asset data.
- Bind explicitly to game-provided values. UI emits commands and events. Scripts use controlled bindings and commands without direct widget or entity access. Resolve localized messages with named values. Map `{icon:gameplay.interact}` to the current binding and `{icon:ammo}` to a game icon.

### Focus and input

- Draw overlays per viewport in ascending layer order, breaking ties by context creation order. Hit-test front to back. Each viewport has one focused context for keyboard, text and navigation. Pointer capture keeps a drag with its widget until release or cancellation.
- The top modal blocks lower contexts and gameplay in its viewport. Save and restore valid focus on open and close. Cancel incompatible capture on modal entry, focus loss or widget removal. Navigate with keyboard and gamepad actions such as `menu.accept`. Use the [input ordering and release rules](input.md#frame). Refresh prompts when the active device or bindings change.

### Layout and paint

Support anchors, flex containers, padding, margins, clipping, property animations and state transitions. Track dirty bindings, layout and paint separately. Reuse unchanged layout and draw data. Update per-view transforms independently. Use bounded buffers and frame scratch with explicit failure on exhaustion.

## Packet ownership

Each UI context owns two draw packets and their bounded arenas, independent of any scene `FramePacket`. The same path serves a HUD, a preview and a loading screen with no active world.

1. The context writes ordered commands, vertices, indices, shader parameters and any copied anchors or local planes into its back packet. Keep no pointers to live models, widgets or temporary layout data.
2. At `render_begin`, publish the completed packet as immutable. Rendering reads frame N−1 while UI builds frame N. Reuse an arena only after its readers finish and uploads have copied the data.
3. Associate world and projected draws with their source scene, view and frame. [Rendering](render.md#game-ui) uses the matching camera.

## Runtime API

```cpp
auto result = ui_system.create_context(viewport);
if (!result) {
    return result.status();
}
const auto context = result.value();
WG_TRY(ui_system.bind_model(context, "pickup"_sid, pickup_model));
WG_TRY(ui_system.show(context, pickup_screen, ui::Placement::projected(item_anchor)));

const auto guide = ui::Placement::world(door_transform, 1.2f, ui::Facing::Fixed);
WG_TRY(ui_system.show(context, tutorial_screen, guide));
WG_TRY(ui_system.set_placement(context, pickup_screen, ui::Placement::projected(next_anchor)));
```

Here the screen handles identify live instances. The guide is 1.2 meters wide. Use `ui::Facing::Viewer` to follow the camera. The model owner keeps data alive until unbound. [Simulation](simulation.md#game-ui) supplies anchor snapshots and removes instances when their owners disappear.

The host adapts platform events to UI input, forwards the consumed flag to `input` and bridges script commands. It supplies read-only views of published UI packets to rendering.

## Custom shaders

Assign a UI Shader (`.wguishader`) per widget and override declared parameters. Use the standard UI Shader when none is specified. As with materials and VFX, cook an embedded graph into a shader library offline.

```yaml
# assets/ui/prompt.wguishader
type: wmoge.render.UiShader
id: 71968051-30f2-4ac7-a025-41e232f6efa0
version: 1
data:
  parameters: [{ name: intensity, value: 1.0 }]
  graph:
    nodes:
      - { name: base, type: widget_color }
      - { name: gain, type: parameter, slot: intensity }
      - name: tint
        type: multiply
        inputs: [{ name: a, source: base.rgb }, { name: b, source: gain }]
    outputs:
      - { name: color, source: tint }
      - { name: alpha, source: base.a }
```

The pixel graph receives UV, widget color, texture access, dimensions and time. The engine retains vertex placement, glyph coverage, clipping, depth policy, blending and batching. Emit ordered 2D draw commands for shapes, images, text and icons with opaque asset references. Batch adjacent compatible draws without reordering translucent elements. The host passes immutable snapshots to [render](render.md#game-ui), retaining resources until retirement.

## Failures

| Problem | Result |
| --- | --- |
| Missing icon | Show a text label |
| Scene, view or frame mismatch | Skip the affected projected and world draws. Keep screen widgets |
| Packet overflow | Report a capacity error and publish an empty packet for that context. Never replay stale draws |

## Memory and threading

Set limits for commands, vertices, indices and arena bytes when creating a context. Packet storage never grows. After simulation, [`update_ui` and `extract_ui`](runtime.md#frame) update widgets and fill the back packet. Both jobs run even without a world. Rendering reads only published packets.

An application-owned context may outlive multiple worlds. Detach world bindings before unloading their owners. On context destruction, stop publishing and retire pending readers before releasing packet storage. GPU resources follow submission retirement.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | Cook widgets and styles, bind data, text and input | M10 |
| 2 | Draw menus, projected prompts and world guides with UI Shaders ([#150](https://github.com/EgorOrachyov/wmoge/issues/150)) | M10 |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Small retained widget set | Menus and the HUD reuse layout and state. Changes need dirty tracking | Rebuilding the tree each frame repeats work for static screens |
| Two packets per context | Menus survive world changes. Each context needs its own bounded storage | Scene-owned packets require a scene even for loading screens |
| Separate projected and world placement | Prompts stay readable while guides follow perspective and depth | A single overlay cannot hide part of a guide behind a wall |
| Pixel graphs for UI Shaders | Authors control appearance while the engine owns clipping and placement | Custom pipelines give more control but complicate batching |
