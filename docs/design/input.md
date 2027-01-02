# Input

[Architecture](../architecture.md#runtime-layers) · [Platform](platform.md#events) · [Simulation](simulation.md#input) · [Config](config.md) · [App](app.md#frame-loop)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`input` turns keys, buttons, sticks and mouse movement into **actions** of the game. It is one L3 runtime module under `engine/code/runtime/input/` with the namespace `wmoge::input`. It depends on `core`, `di`, `math`, `platform`, `io`, `schema`, `serialization` and `config`.

| Module | Knows |
| --- | --- |
| [`platform`](platform.md#events) | "Key E was pressed" |
| **`input`** | "The player wants to interact" |
| Game | What interacting does |

**Game code never asks for keys, only for actions.** It is therefore the same for keyboard and gamepad, and players can change their keys.

| Concern | Owner |
| --- | --- |
| Events, cursor, names of keys | [`platform`](platform.md#window-system) |
| Passing actions to a world | [`simulation`](simulation.md#input) |
| Buttons, text fields, icons and the menu for changing keys | `ui` and the game |

## Actions

| Kind | Example | Value |
| --- | --- | --- |
| `Button` | Interact, reload | Pressed, held, released, time held |
| `Axis` | Zoom, change weapon | Number |
| `Axis2D` | Walk | Direction with a length of at most 1 |
| `Look` | Look around | **Angle turned in this frame** |

`Look` is separate because a mouse reports a distance and a stick a speed. `input` converts both to an angle, so camera code needs no special cases.

```cpp
if (input.is_pressed("gameplay.interact"_sid)) { ... }
const Vec2 walk = input.get_axis2d("gameplay.move"_sid);
```

A press shorter than a frame still counts, except on gamepads, which `platform` [checks once per frame](platform.md#events).

### Action sets

The same key means different things in the game and in a menu, so actions belong to sets. Active sets form a stack.

| Set | Cursor | Sets below keep working |
| --- | --- | --- |
| `gameplay` | Captured | — |
| `inventory` | Visible | No |
| `menu` | Visible | No |
| `debug` | Unchanged | Yes |

The set `debug` is for keys of the game, such as a free camera. The [debug UI](debug-ui.md#input) does not use actions.

- Opening the inventory pushes its set, and closing it removes the set.
- A press goes to the highest set that uses it. If a set does not let others work, all actions below are released.
- **A key held while the sets change counts for a `Button` only after its release.** Otherwise, the E that closes a note would open the door behind it. `Axis` and `Axis2D` work again at once, so the player keeps walking.
- Toggled buttons of a blocked set are switched off.
- `input` reports the cursor mode of the highest set that states one. The program applies it to the window.

## Files

| File | Contents |
| --- | --- |
| `input/actions.yaml` | Which sets and actions exist |
| `input/layouts/<name>.yaml` | Which keys trigger them |
| `input.wgcooked` | Both of them in one file for Shipping, written by `wmoge_project_cooker` |
| `user:/input.cfg` | [Changes of the player](#file-of-the-player) |

```yaml
# input/actions.yaml
sets:
  - name: gameplay
    cursor: Captured
    actions:
      - { name: move,     kind: Axis2D }
      - { name: look,     kind: Look }
      - { name: interact, kind: Button }
      - { name: aim,      kind: Button, mode: Hold }
  - name: menu
    cursor: Visible
    actions:
      - { name: accept, kind: Button, locked: true }
  - name: debug
    pass_through: true                # Sets below keep working
    actions:
      - { name: fly, kind: Button }
```

As with the [lists of worlds](runtime.md#files), the executable supplies a loader. A development module reads YAML, and Shipping reads cooked files. `input` owns the schemas.

### Layouts

A layout assigns the actions to one kind of device, `KeyboardMouse` or `Gamepad`.

```yaml
# input/layouts/keyboard_default.yaml
layout: keyboard_default
device: KeyboardMouse
gameplay:
  move:     { up: W, down: S, left: A, right: D }
  look:     MouseMotion
  interact: E
  aim:      MouseRight
  zoom:     { positive: E, negative: Q }     # Two keys for an Axis
  sprint:   [LeftShift, MouseExtra1]         # Up to two keys
```

```yaml
# input/layouts/gamepad_left_handed.yaml
layout: gamepad_left_handed
based_on: gamepad_default          # Only the differences follow
gameplay:
  move: RightStick
  look: LeftStick
```

- A project can supply several layouts per device. The player chooses one for each.
- **There is one virtual gamepad.** Xbox, PlayStation and other gamepads map to it by the position of their buttons. The brand only decides which icons are shown.
- An action has up to two bindings per layout, or one group of directions such as WASD.
- Keys are positions on the keyboard, so WASD also works on a French one.
- Names of mouse and stick controls are `MouseLeft`, `MouseMotion`, `MouseWheel`, `LeftStick` and so on. Pressing a stick is `LeftStickPress`. All other names come from [`platform`](platform.md#events).
- Another kind of device, such as a touchscreen, would be a new value of `device`.

A binding can also state `invert`, `scale` and, for sticks and triggers, `dead_zone`. An empty list `[]` removes the keys of the base layout.

- `LeftTrigger` and `RightTrigger` work for an `Axis`, and for a `Button` from half of the way.
- With a sensitivity of 1, the mouse turns 0.1° per unit and a stick 180° per second.

## Combinations

```yaml
gameplay:
  reload:      R
  check_ammo:  Shift+R
  quick_heal:  LeftShoulder+X
  rotate_item: LeftShoulder+RightStick
```

1. **The last key triggers, and the others must already be held.** Up to two keys can be held in addition.
2. **The longer combination wins.** Shift+R checks the ammo and does not reload.
3. **Other held keys do not matter.** E still interacts while the player sprints with Shift, unless Shift+E has its own action.
4. A press belongs to one action until its release. An action started by a combination ends when one of its keys is released. Releasing Shift first does not cause a reload.
5. The held key keeps its own continuous action, so Shift still sprints during Shift+R.
6. **If a held key was used in a combination, its own `Tap`, `Hold` and `DoubleTap` are cancelled.** A key can therefore be a flashlight when tapped and part of a combination when held.

These rules cause no delay. Combinations with a stick, the mouse or its wheel work the same way: while the button is held, the plain action of the stick gets zero.

`Shift`, `Ctrl` and `Alt` mean either side, `LeftShift` only one. Pressing two buttons at the same time in any order is not supported, because each would have to wait for the other.

The text form is parsed only when a file is loaded. Cooked files contain numbers.

## Triggers

| Trigger | Fires | Default time |
| --- | --- | --- |
| `Press` | At once. The default | — |
| `Hold` | After the time | 0.4 s |
| `Tap` | On release, if it came earlier than `Hold` would fire | 0.4 s |
| `DoubleTap` | On the second press | 0.3 s between both presses |

```yaml
# Keyboard
  reload:     { key: R, trigger: Tap }
  check_ammo: { key: R, trigger: Hold }
  dodge:      { keys: [W, A, S, D], trigger: DoubleTap }
# Gamepad
  dodge:      B
```

- The trigger belongs to the layout, because a gamepad may have a free button where the keyboard needs a double tap.
- With several keys, the same one must be tapped twice. The game takes the direction from `move`.
- A double tap can share a key with `Press`. Walking starts at once, and the second press also dodges.
- **Only `Tap` on a key that also has a `DoubleTap` waits** until no second press can follow.
- `get_hold_progress(action)` returns 0 to 1, for a ring around the icon.
- Times are measured in real time from the time of the events.

**Hold or toggle.** The `mode` of a button decides how long it stays active: `Hold` while the key is held, `Toggle` until the next press. The player can change it per action. Game code only asks whether the action is active, and can end a toggled one with `reset_toggle`, for example when the player is exhausted.

Avoid `Tap` and `DoubleTap` on Shift, because pressing it five times opens a system window in Windows. Simple keyboards cannot report every combination of three keys.

## Devices

- Keyboard, mouse and gamepads control the same actions of one player.
- `get_active_device()` returns the device used last, with the brand of a gamepad. The UI uses it to show "E" or a button icon. Small movements of a stick or the mouse do not change it.
- `get_binding(action)` returns what to show for the active device. For keys, `platform` supplies the letter of the player's own keyboard.
- One gamepad works at a time. Pressing something on another one switches to it.
- If the active gamepad disconnects, its actions are released and `was_gamepad_lost()` returns true for one frame, so the game can pause.

### Vibration

```cpp
input.play_vibration({.strong = 0.8f, .weak = 0.3f, .duration = 0.2f});

const VibrationHandle heartbeat = input.start_vibration({.strong = 0.4f});
input.set_vibration(heartbeat, {.strong = 0.6f});
input.stop_vibration(heartbeat);
```

- `strong` and `weak` are the two motors of common gamepads, from 0 to 1. If several effects run, the strongest value counts for each motor.
- Vibration goes to the active gamepad only and stops when the window loses focus.
- Systems of a world send a message instead of calling `input`.

**The API is declared, but has no effect.** GLFW cannot control the motors on any system, so this needs a patch of GLFW. Calls are valid and do nothing until then.

## Frame

```cpp
for (const platform::Event& event : m_window_system->pump_events()) {
    handle_window_event(event);
    bool is_consumed = false;
#if WG_ENABLE_NON_RETAIL
    is_consumed = m_debug_menu->process(event);
    if (m_debug_menu->has_taken_control()) {
        m_input.release_all();
    }
#endif
    is_consumed = is_consumed || m_ui.process(event);
    m_input.process(event, is_consumed);
}
m_input.update(time.elapsed, platform::Clock::now());
simulation::set_input(world, m_input);
WG_TRY(m_runtime.execute_frame(time.elapsed));
```

- **The UI sees events before `input`.** A click on "Resume" does not fire a shot, and typing a name does not move the player.
- A consumed event starts no action. **Releases always count**, so no key stays stuck.
- In Debug and Development, the [debug UI](debug-ui.md#input) comes before the UI. `has_taken_control()` is true only for the event that gives it control. `release_all()` then releases all actions and sets all axes to zero, as when the window loses focus.
- [Game UI](ui.md#contexts-and-updates) receives clicks and text as events. Route pointer events by capture or hit test and navigation to the focused context. When a modal opens, release held gameplay actions for that viewport and suppress new gameplay actions until it closes. Continue processing releases. Moving through menus uses actions such as `menu.accept`. Resolve action icons with `get_active_device()` and `get_binding(action)`. Refresh both text labels and icons after rebinding or device changes.
- The [simulation design](simulation.md#input) describes how actions reach the systems of a world.

### Editor

- The editor has its own `InputSystem` with shortcuts such as `Ctrl+S`. A running game has a second one with the actions of the project, so they cannot disturb each other.
- A click into the game view gives input to the game. **Shift+Escape** returns it to the editor, because Escape alone usually opens the menu of the game.
- When the game view loses input, all its actions are released.

## Changing keys

```cpp
WG_TRY(input.begin_capture("gameplay.interact"_sid, slot));      // "Press a key..."

if (const auto& result = input.get_capture_result()) {           // For one frame
    WG_TRY(input.set_binding("gameplay.interact"_sid, slot, result->binding, input::ConflictRule::Swap));
}
input.save_bindings();
```

1. While waiting, no action fires. Escape cancels, as do five seconds without a key.
2. Keys are taken **on release**, so the player can enter `Shift+R`.
3. The result names an action that already uses the binding. `ConflictRule` decides whether to swap both, replace the other one or change nothing.
4. `locked` actions cannot be changed, so players cannot lock themselves out of the menu.
5. `reset_bindings(layout)` restores the defaults.

The menu changes keys and buttons, but not triggers, sticks, the mouse or its wheel. A slot is one of the two keys of an action, or a direction in the order up, down, left, right.

### File of the player

```text
# user:/input.cfg
keyboard_default.gameplay.interact = F, Enter
gamepad_default.gameplay.interact = Y
gameplay.aim.mode = Toggle
```

- The file uses the [line format of settings](config.md#file-format), but is separate, because actions are not fixed fields of a schema.
- Only changes are written, so new defaults of an update still reach the player.
- Keys are listed in the order of their slots. An empty item means no key.
- It is written by the same class as the [player options](config.md#saving), `config::PlayerFile`, through durable replacement in the background.

### Settings

| Setting | Default | Changed by the player |
| --- | --- | --- |
| `input.mouse_sensitivity`, `input.stick_sensitivity` | 1.0 | Yes |
| `input.invert_look` | `false` | Yes |
| `input.stick_dead_zone` | 0.15 | Yes |
| `input.vibration` | 1.0 | Yes |
| `input.keyboard_layout`, `input.gamepad_layout` | `keyboard_default`, `gamepad_default` | Yes |
| `input.hold_time`, `input.double_tap_time` | 0.4 s, 0.3 s | No |

## Failures

| Problem | Result |
| --- | --- |
| Unknown key, action or layout, circular `based_on`, invalid file of the project | Startup fails. All errors are reported together with file and name |
| Same key, held keys and trigger twice in one set | Startup fails, with the names of both actions |
| `Press` with `Tap` or `Hold` on the same key | Warning, because both fire |
| Bad line or unknown action in the file of the player | The line is ignored with a log entry, and the default applies |
| Unknown layout in the settings | The default layout of the device applies, with a warning |
| Window loses focus, or [events were lost](platform.md#events) | All actions are released |
| Saving fails | Changes last until the program ends. `get_save_status()` reports it |
| Unknown action in code | Programming error |

## Memory and threading

- Storage for at most 16 sets, 256 actions and all layouts is reserved at startup. A frame allocates nothing.
- `InputSystem` belongs to the main thread. Systems read the [copy in their world](simulation.md#input).
- It has no other source than events, so tests can supply their own.

## Delivery

| Step | Contents | Milestone |
| --- | --- | --- |
| 1 | Actions, sets, layouts, devices, passing to a world | M08 |
| 2 | Combinations, triggers, toggle | M08 |
| 3 | Changing and saving keys, vibration API without effect | M08, at the latest M10 |

M08 moves a camera, and the editor in M09 needs shortcuts.

Later: several local players, touch, motion controls.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Fixed kinds and triggers | Small and predictable. A new one needs engine work | Extensible interactions and processors as in Unity are flexible, but their conflicts are hard to understand |
| State read once per frame | Fits ECS systems and has a clear order | Callbacks run at unexpected times |
| Actions and layouts in separate files | Several layouts share the same actions | One file is shorter but repeats actions for every layout |
| One virtual gamepad | One layout works for all brands | A layout per brand multiplies the work |
| Longer combination wins | No delay and easy to predict. The held keys must be pressed first | Waiting for further keys delays every press |
| Trigger in the layout | Each device can use what suits it | A trigger in the action forces the same on all devices |
| `Look` as an angle | Mouse and stick work without special cases | A common axis mixes distance and speed |
| Text form for combinations | Short, also for the player's file. Needs a small parser | Structured entries are longer and hard to edit by hand |
| Vibration without effect | Game code can already use it | Leaving it out means changing game code later |
| Two objects in the editor | Shortcuts and game cannot disturb each other | One object needs rules for which side owns each key |

## References

- [Unity Input System](https://docs.unity3d.com/Packages/com.unity.inputsystem@1.11/manual/index.html)
- [Input mapping in CRYENGINE](https://www.youtube.com/watch?v=uTmHUIypR-4)
- [GLFW input guide](https://www.glfw.org/docs/latest/input_guide.html)
