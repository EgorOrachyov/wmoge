# Debug UI

[Architecture](../architecture.md#runtime-layers) · [Config](config.md#live-settings) · [Runtime](runtime.md#frame) · [Render](render.md#debug-ui) · [Input](input.md#frame) · [Debug draw](debug-draw.md) · [DI](di.md)

**Status** — Steps 1 to 3 of the [delivery](#delivery) are implemented. The triangle sample draws the menu until `render` exists. See [decisions](#decisions).

## Scope and dependencies

`debug_ui` is a text menu inside the running game. It shows statistics, changes values and triggers actions, with a keyboard or a gamepad. It is one L1 runtime module under `engine/code/runtime/debug_ui/` with the namespace `wmoge::debug_ui` and depends on `core`, `math`, `di` and `platform`.

| Concern | Owner |
| --- | --- |
| Panels, navigation, layout, tweakables | `debug_ui` |
| [Live settings](config.md#live-settings) | `config` |
| Update once per frame, panel of settings | [`runtime`](runtime.md#frame) |
| Pass and shader | [`render`](render.md#debug-ui) |
| Contents of a panel | The module it describes |
| Lines and shapes in a world | [`debug_draw`](debug-draw.md) |

**The debug UI does not exist in Shipping.** Every use is inside `#if WG_ENABLE_NON_RETAIL`, so a forgotten guard is a compile error. Only the macro [`WG_TWEAKABLE`](#tweakables) works everywhere.

The menu for players belongs to `ui`, the interface of the editor to its plugins.

## Values that can change

| Kind | Use | In Shipping |
| --- | --- | --- |
| [Tweakable](#tweakables) | Finding a good number, which then stays fixed | Constant in the code |
| [Live setting](config.md#live-settings) | Value that the project or player still sets | Setting |
| Field of an asset or component | Value of one material, prefab or enemy | Asset |

**Tweakables and live settings change only in [`begin_frame`](runtime.md#frame).** The previous frame is finished, and simulation and rendering have not started. Both therefore see the same values for the whole frame, without locks. Player options change at a similar point, when the program [stores them](config.md#changing-settings) between frames.

**Background tasks and other threads never read these values directly**, because they run across frames. The code that starts a task copies the values into its data. A change then applies to the next task.

### Tweakables

```cpp
// camera_sway.cpp, next to the code that uses them
WG_TWEAKABLE(f32, SWAY_AMOUNT, 0.15f, 0.0f, 1.0f);   // Default, minimum, maximum
WG_TWEAKABLE(bool, SWAY_ENABLED, true);

const f32 offset = SWAY_AMOUNT * std::sin(time);
```

| Build | The macro becomes |
| --- | --- |
| Debug, Development | A `debug_ui::Tweakable<f32>` that converts to its value. It is initialized at compile time and cannot be copied |
| Shipping | `constexpr f32 SWAY_AMOUNT = 0.15f;`, without name or limits |

| Type | Arguments after the default | Control |
| --- | --- | --- |
| `bool` | None | On and off |
| `i32`, `u32`, `f32` | Minimum and maximum | Steps |
| Enum | None | List of names from `to_string`. Values are consecutive and end with `Count` |
| `Vec2`, `Vec3`, `Vec4` | Minimum and maximum of every component | One line per component |
| `Color` | None | One line per channel |

- Use them only at namespace scope in source files, so they never cross a library boundary.
- **The number in the code is the final value.** Files and the command line cannot change it, because Development and Shipping would then differ.
- They apply to the whole program, not to one world.
- A panel shows them with `panel.tweakable(SWAY_AMOUNT)`. Nothing registers itself.
- Debug asserts when a background task reads one. The [execution context](memory.md#tracking-and-bootstrap) gets the permission `allow_frame_data` for this. Plain fields of live settings cannot be checked.

### Keeping values

Changes are lost when the program ends. **Export changes** in the menu writes them to `user:/live_changes.cfg`.

- Settings use the [format of `game.cfg`](config.md#file-format), ready to copy into `project:/config/game.cfg`.
- Tweakables are comments with the old and new value, to copy into the code.
- The program never reads this file. Forgotten local values would otherwise cause confusing bugs.

## Panels

A module describes its panels in one separate source file. A small service connects them to the menu:

```cpp
// asset_debug_ui.cpp, everything inside #if WG_ENABLE_NON_RETAIL
class AssetDebugUi {
public:
    AssetDebugUi(debug_ui::DebugMenu& menu, AssetSystem& assets) noexcept
        : m_menu(menu), m_assets(assets) {}

    Status initialize() { return m_menu.add_panel("Assets/Loading", *this); }
    void   shutdown() { m_menu.remove_panels(*this); }

    void draw_debug_panel(debug_ui::DebugPanel& panel) {
        panel.value("Loading", m_assets.get_stats().active_loads);
        panel.checkbox("Show paths", m_show_paths);
    }

private:
    debug_ui::DebugMenu& m_menu;
    AssetSystem&         m_assets;
    bool                 m_show_paths = false;
};

void register_debug_ui(di::ServiceRegistry& registry) {
    registry.bind<AssetDebugUi>().to_self().with<debug_ui::DebugMenu, AssetSystem>().lifecycle();
    registry.require<AssetDebugUi>();   // Nothing depends on it, so DI would skip it
}
```

The program chooses which modules show panels:

```cpp
#if WG_ENABLE_NON_RETAIL
debug_ui::register_services(services);
asset::register_debug_ui(services);
render::register_debug_ui(services);
#endif
```

- The described system knows nothing about the menu. DI shuts the panel service down first, so a panel never outlives what it shows.
- Plugins register the service in `register_services`. They depend on `Maybe<debug_ui::DebugMenu>` and add no panel without a menu.
- Games do the same. A panel for data of a world receives `world::WorldManager`.
- A slash in the name creates a submenu. Two panels with the same name are an error.

| Function of `DebugPanel` | Effect |
| --- | --- |
| `heading`, `text`, `value` | Show something |
| `checkbox`, `slider`, `select` | Change a variable of the caller. Return true if it changed. `slider` fits all number types, `select` names, a function or an enum |
| `tweakable` | Change a [tweakable](#tweakables) |
| `button` | Returns true when pressed |

**A panel runs only while it is visible**, once per frame on the main thread in `begin_frame`. No frame job runs then, so it can read worlds and change its own system. Background tasks may still run, so the usual rules of the system apply to them. Panels must stay short, because everything else waits.

A pinned panel stays on screen when the menu is closed, for example for frame times.

| First panels | Service in |
| --- | --- |
| Settings, frame times, jobs, memory, worlds and entities | `runtime` |
| Assets and file loading | `asset` |
| GPU memory, passes, [debug views, tuning](render-deferred.md#debug-tools) | `render` |

## Frame

1. The program sends [events](#input) to the menu, which only remembers them.
2. `begin_frame` calls `DebugMenu::update`. It runs the visible panels, which change values, and collects the quads.
3. `render_build` [draws them](render.md#debug-ui) in the same frame.

```cpp
struct DebugQuad {
    u32 position;   // x and y in pixels, 16 bits each
    u32 size;
    u32 color;      // sRGB with alpha
    u32 glyph;      // Character code, zero fills the rectangle
};
```

- `debug_ui` knows only text and rectangles, no GPU. Tests read the text without a window, and headless programs can skip drawing.
- The program states the size of the image and its scale with `set_viewport`. Letters are 8×16 pixels, enlarged by whole numbers on dense displays, as far as a panel still fits into the image.
- Text is ASCII. Other characters appear as `?`.

## Input

**The menu sees events before the UI of the game and [`input`](input.md#frame).** It reads fixed keys, not actions, because projects replace the action files and Shipping contains them. It must also work while these files are broken.

| State | Keys, mouse and gamepad go to | Change |
| --- | --- | --- |
| Closed | Game | `F1` opens the menu |
| Open, menu has control | Menu | `F1` closes it, `Tab` gives control to the game |
| Open, game has control | Game. The menu stays visible | `F1` returns control to the menu |

| Keyboard | Gamepad | Effect |
| --- | --- | --- |
| `F1` | Hold `Back`, press the right stick | Open, close, take control |
| `Tab` | `Y` | Give control to the game |
| Arrow keys | D-pad | Move, change the value |
| `Shift` with arrow keys | Right shoulder with D-pad | Change ten times faster |
| `Enter` | `A` | Open, press, type a number |
| `Escape` | `B` | Back. Closes the main menu |
| `P` | `X` | Pin the panel |

- While the menu has control, it consumes all presses, text, mouse movement and sticks. The cursor mode stays unchanged.
- **When it takes control, the program calls [`InputSystem::release_all`](input.md#frame).** Otherwise, a stick held at this moment would keep the player walking, because its return to the center is consumed.
- Each frame executes one command, and the others wait. Every step is therefore visible, and a changed value is applied before the next change.
- The D-pad repeats while it is held.
- Releases always reach the game. It ignores those without a press.
- A key pressed in the menu does nothing in the game, even if it is still held when the menu closes.
- Window events, connected and disconnected gamepads and lost events always pass through.
- The game continues while the menu is open. An entry pauses the world.
- In the editor, the menu belongs to the running game and receives only what the game view receives.
- The first button of the gamepad combination still reaches the game, so `Back` may open its map. Avoiding this would delay `Back` in the game.

## Memory and failures

- Panels, pins and up to 16,384 quads, 256 KiB, are reserved at startup. A frame allocates nothing from the heap.
- If the quads are used up, the rest is cut off and the menu says so.
- `add_panel` returns `OutOfCapacity` above 256 panels.
- `DebugMenu` belongs to the main thread. Rendering only reads the finished list.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | `live` in [`schema`](schema.md#settings) and [`config`](config.md#live-settings) | M07 |
| 2 | Tweakables, menu, panels and navigation, tested through their text | M07 |
| 3 | Update in `begin_frame`, panels of `runtime` and `asset`, export | M07 |
| 4 | [Pass and shader](render.md#debug-ui), panels of `render`, `release_all` | M08 |

Conditions that become constant in Shipping, such as `if (SWAY_ENABLED)`, cause no warnings in the supported compilers.

Later, if needed: a text console, graphs over time, control from another computer.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Own text menu | Small, works with a gamepad, testable without a window. No windows, plots or mouse | Dear ImGui has all of these but is a large library in the runtime. It stays in the [editor](../dependencies.md) |
| Panels as functions | No copies of values and no lifetime of single entries. Closed panels cost nothing | Registered pointers to variables are shorter but dangle easily and cannot show calculated values |
| Separate panel service | Systems contain no guards and do not depend on the menu. About 15 lines per module | Calling `add_panel` in the system is shorter but spreads both |
| Nothing in Shipping | Players cannot reach it, and the compiler finds forgotten guards | Empty functions need no guards but hide mistakes |
| Tweakables in C++ | One line next to the code, no cost in Shipping | Fields of a schema need generated code and can be set in files |
| Changes only in `begin_frame` | No locks, and all systems of a frame agree | Atomic values protect single numbers but not vectors, and could change during a calculation |
| Fixed keys | Work without action files | Actions would ship with the game and conflict with its layouts |
