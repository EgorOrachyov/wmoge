# Scripting

[Architecture](../architecture.md#product-structure) · [Simulation](simulation.md#order-of-a-frame) · [ECS](ecs.md#messages) · [Schema](schema.md#script-apis) · [Asset](asset.md#files) · [Saves](save.md) · [Game UI](ui.md#screens) · [Plugins](plugin.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

Scripts connect the parts of a game: an encounter, a puzzle, a door with a code. **They only orchestrate.** Everything expensive is C++.

| Module | Layer | Depends on | Contents |
| --- | --- | --- | --- |
| `scripting` | L3 | `core`, `di`, `math`, `debug_ui`, `schema`, `asset`, `save` | VM, loading, messages, panel. Knows no ECS |
| `script_api` | L4 | `scripting`, `simulation`, `world`, `ecs` and the L3 modules it offers | Component, system, [screens](#screens) and [APIs](#native-functions) of the engine |
| `script_tools` | Development | `schema_tools`, `cooking` | Compiler, `wmoge_script_tool` |

The code is under `engine/runtime/scripting/` with the namespace `wmoge::scripting`, and the other modules accordingly. A game without scripts leaves them out.

| First version | Later |
| --- | --- |
| Scripts, libraries, script data, screens | [Node graphs and behavior trees](#node-graphs) |
| Native functions with `await`, messages | Breakpoints |
| Panel, trace, reloading | Auto-completion in VS Code |

## Language

One file is one script, with at most one block around the code:

```text
// scripts/encounters/ward_encounter.wgscript
script WardEncounter [id("0f6d2b0a-3f5e-4a0c-8a58-6f0f7a5f9d21"), save_state];

import "scripts/common/signals.wgscript";

started_by:  array<entity, 4> [required];
nurse:       entity [required];
exit_door:   entity [required];
search_time: f32 = 12.0 [range(1, 60), unit("s")];
visits:      i32 = 0 [save];

state waiting [start] {}

on Activated(event) from started_by in waiting { goto search; }

state search {
    visits += 1;
    exit_door.lock();
    if (!resumed) { await nurse.speak("nurse.ward.who_is_there"); }

    await any { wait(get_patience()); nurse.wait_until_calm(); }
    goto escape;
}

state escape {
    await all { nurse.play("scream"); flicker(exit_door, 5); }
    exit_door.unlock();
}

sequence flicker(target: entity, times: i32) {
    for (i in 0..times) {
        target.set_light(false);
        await wait(0.1);
        target.set_light(true);
        await wait(0.1);
    }
}

func get_patience() -> f32 {
    var factor = 1.0 / (visits as f32);
    return search_time * factor;
}
```

**Fields, types and attributes look as in [schemas](schema.md#language).** The header holds the asset ID, written by the editor or tool, and metadata.

| Block | Meaning |
| --- | --- |
| Field | Variable of the script, visible in the editor |
| `state` | Its steps run when it becomes active. Exactly one is active. After the last step, it stays active and waits for events |
| `on` | Reacts to an event or message. `from` names a [linked object](#links-between-objects), and `in search` limits it to one state. `on Exit in search` runs when leaving |
| `sequence` | Steps that may wait, change fields and start actions |
| `func` | **Pure:** reads, calculates and returns. Cannot change fields, start actions or wait |

- `goto` changes the state and ends the current steps.
- Flow: `if`, `else`, `while`, `for`, `match`, `break`, `continue`, `return`.
- `target.lock()` is another form of `lock(target)`.
- Types are checked while compiling. Those of local variables are found automatically.
- **The language has no names or IDs of entities.** A script reaches other objects only through its fields, which are set in the scene.
- Not included: classes, inheritance, generic types, lambdas, exceptions, global variables and **recursion**.

### Types

| Group | Types |
| --- | --- |
| Basic | `bool`, `i32`, `f32`, enums |
| Math | `Vec2`, `Vec3`, `Vec4`, `Quat`, `Transform`, `Color` |
| Engine | `entity`, `object`, `ref<Sound>`, `string_id` |
| Text | `string` for constants, `string<64>` for variables |
| Lists | `array<entity, 8>` with a fixed length. `list<i32, 16>` with a fixed limit, `append`, `remove` and `length` |
| Own | `struct`, `enum`, `message` and [`data`](#script-data) from libraries |

`i32` becomes `f32` only with `as`. Structs are values and are copied.

### Waiting

| Code | Effect |
| --- | --- |
| `await f();` | Start and wait |
| `f();` | Start and continue |
| `await all { a(); b(); }` | Wait until all are done |
| `await any { a(); b(); }` | Wait until the first is done and cancel the others |
| `var hit = await next(Damage);` | Wait for an event |

- **Changing the state cancels everything the old one started.** No forgotten timer opens a door two rooms later.
- Canceling ends the waiting. Whether the action itself stops is [declared by its function](#native-functions).
- Functions that are useless without waiting, such as `wait`, need `await` outside of `all` and `any`.
- Times follow the time of the world and stand still while it is paused.

### Libraries

```text
// scripts/common/doors.wgscript
library Doors [id("5b0c6f1e-7f0e-4d55-9d0c-0a3b8f4b7e11")];

enum   LockKind  { None, Key, Code }
struct DoorSetup { kind: LockKind; key: string_id; open_time: f32 = 0.8 [unit("s")]; }
message Alarm    { level: i32; }

sequence open_slowly(door: entity, setup: DoorSetup) { ... }
```

- A library contains structs, enums, messages, data types, constants, functions and sequences. It has no fields and no states.
- **Only libraries can be imported**, without cycles. Imports are not passed on.
- **Import paths start at the `assets/` folder** of the project, engine or plugin that contains the script, such as `"scripts/common/signals.wgscript"`. They are never relative to the importing file. A library of the engine or a plugin needs its complete path, such as `"engine:/assets/scripts/common/math.wgscript"`.
- Imports are the only references between assets by path instead of ID. After moving a library, change its imports. A missing file is a compile error that names the import.
- If two names clash, write `Doors.Alarm`. Names of libraries are unique in a project.
- Library code is compiled into each script that uses it. A change cooks these scripts again.

## Environment

**Every script sees the APIs of its project without importing them.** Plugins add more.

| Name | Source | Examples |
| --- | --- | --- |
| Always there | Language | `self`, `resumed`, `wait`, `next`, `send`, `emit`, `log`, `random`, `exists`, math |
| `world` | Engine | Time, spawning, regions |
| `audio`, `animation`, `physics` | Engine | `audio.set_music("chase")` |
| `ui` | Engine | `ui.open(keypad)` |
| `facts` | A future facts plugin | `facts.is_set("met_anna")` |
| `game` | The game | `game.give_item(...)` |

- `self` is the entity that carries the script. `resumed` is true after [loading or reloading](#saving-and-reloading).
- **The state behind an API is [world data](ecs.md#world).** Each world has its own, so the preview and the game never mix.
- `nurse.speak(...)` finds the function in any API. If two match, write `audio.speak(nurse, ...)`.
- A name from a disabled plugin is a compile error. A cooked script lists the APIs it needs, which are checked again while loading.
- [User packages](../architecture.md#user-packages) see only the APIs that the game allows.

## Native functions

**APIs live in their own modules.** `audio`, `render` and the others know nothing about scripts. A plugin that offers functions to scripts has such a module too.

```text
// engine/runtime/script_api/schemas/audio_api.wgschema
api audio {
    func  set_music(name: string_id);
    func  is_playing(target: entity) -> bool [pure];
    async speak(speaker: entity, line: string_id) -> bool [on_cancel(stop)];
    async play_sound(target: entity, sound: ref<Sound>) -> bool [on_cancel(finish)];
    event SoundFinished;
}

api world {
    expose Light { intensity, color }     // lamp.Light.intensity = 2.0;
}
```

| Declaration | Meaning |
| --- | --- |
| `func` | Returns at once. `[pure]` allows it in a `func` of a script |
| `async` | Can be awaited. `on_cancel` states whether the action stops or finishes |
| `event` | Makes an [ECS message](ecs.md#messages) visible to scripts |
| `[global]` | Attribute of a function that needs no world, for [screens](#screens) such as a loading screen |
| `expose` | Makes fields of a component readable and writable. `[pure]` allows only reading |

The [schema compiler](schema.md#script-apis) generates all conversions. Only the function itself is written by hand:

```cpp
ScriptWait audio_speak(ScriptCall& call, ecs::Entity speaker, StringId line) {
    const Result<SoundHandle> sound = play_line(call.world(), speaker, line);
    if (!sound.is_ok()) {
        return call.finish(false);
    }
    return call.wait_for(sound.value());
}
```

- Sounds, animations and queries already promise one message for their end. A generic system turns it into the end of `await`.
- Other work uses `call.start()`. It returns a handle for a later `complete(result)`, from any thread. Completing a canceled call does nothing.
- **The script compiler reads the same files**, so it needs no game DLLs. The editor shows their comments as help.
- New entities and components are recorded as [commands](ecs.md#structural-changes).

## Messages

```text
send(nurse, Alarm { level = 2 });

on Alarm(event) { threat = event.level; }
```

- Events of the engine and messages of scripts look the same.
- **Scripts talk only through messages** and never read fields of each other.
- Messages of scripts arrive in the next frame, in the order they were sent. Events of the engine have no fixed order within a frame.
- `event.sender` is the object that sent the message.
- A handler runs once at a time. Up to 8 further messages wait for it, or none with `[skip]`. Leaving the state drops them.

### Links between objects

**Scripts are written without knowing each other and connected in the scene.** They share only a message from a library:

```text
// scripts/common/signals.wgscript
library Signals [id("3e8f5d0a-6b1c-4f27-9a43-d2c7b5e81f60")];

message Activated   { by: entity; }
message Deactivated { by: entity; }
```

```text
// scripts/objects/trigger.wgscript
script Trigger [id("a91c7e24-0d35-4b8e-b6f2-5c8e1d7a3094")];
import "scripts/common/signals.wgscript";

on TriggerEntered(event) {
    if (event.other.is_player()) { emit(Activated { by = event.other }); }
}
```

```text
// scripts/objects/door.wgscript
script Door [id("f4b26c13-9e70-4a5d-8c1b-7d3e0a962f58")];
import "scripts/common/signals.wgscript";

opened_by: array<entity, 4>;

on Activated(event) from opened_by   { self.open(); }
on Deactivated(event) from opened_by { self.close(); }
```

The scene connects them:

```yaml
- id: 51
  name: hallway_trigger
  components:
    wmoge.script_api.Script: { script: scripts/objects/trigger.wgscript }
- id: 40
  name: ward_door
  components:
    wmoge.script_api.Script: { script: scripts/objects/door.wgscript, fields: { opened_by: [51] } }
```

Any object that emits `Activated` can open this door, such as a trigger, lever or code panel. One trigger can open many doors.

| Code | Receivers |
| --- | --- |
| `emit(message)` | All scripts that are linked to this object. None is no error |
| `send(target, message)` | The script of one object |
| `on Activated(event)` | Messages sent to this object |
| `on Activated(event) from opened_by` | Messages emitted by the linked objects |

- `from` takes a **field** of type `entity` or `object`, or a fixed array of them. An empty field is allowed unless it is `required`.
- Such fields cannot change while the script runs.
- `from` also receives events of the engine from linked objects, such as `on Died(event) from nurse`. The nurse needs no script for this.
- `entity` connects objects of one file. An `object` field reaches [persistent objects](world.md#persistent-objects) in other regions. The link works whenever both are loaded.
- **Messages are not stored for unloaded objects.** What must survive belongs in a saved field or in facts.
- The editor draws links as lines between the objects.

## Script data

A `data` type is a struct with its own asset files. Games without C++ and user packages can define their own.

```text
// scripts/common/weapons.wgscript
library Weapons [id("c2a4e1b3-3d1f-4b7c-8b0e-5e6f0d9a7c42")];

data Weapon {
    damage:   f32 = 10.0 [min(0)];
    reload:   f32 = 1.5 [unit("s")];
    shot:     ref<Sound>;
    upgrades: array<ref<Upgrade>, 4>;
}
```

```yaml
# assets/scripts/weapons/pistol.wgdata
type: wmoge.scripting.ScriptData
id: 7c1d52f0-90f2-4b0e-9a55-3a1f6f1e8d10
version: 1
definition: Weapons.Weapon
data: { damage: 25, shot: 2b7e0f6c-41d3-4a0e-8f0b-6a5f0f6b9c11 }
```

- Script data never changes while the game runs.
- Files store only values that differ from the default. New fields get their default, and renamed ones use `[was("old_name")]`.
- **Data that C++ systems read needs a [schema](schema.md)** instead. Scripts then read it through an API.

## Scripts in a scene

### Script component

A script is attached like any other component, to a node of a scene, region or prefab:

```yaml
- id: 52
  name: ward_encounter
  persistent: Fixed
  components:
    wmoge.script_api.Script:
      script: scripts/encounters/ward_encounter.wgscript
      fields: { started_by: [51], nurse: 31, exit_door: 40, search_time: 20 }
```

| Use | Place |
| --- | --- |
| Object with its own logic, such as a door | Root of its prefab |
| Encounter, puzzle | Empty node in the region |
| Story of the whole level | Empty node in the scene file, so it is always loaded |

- Only changed values are stored, by name. Entities are node IDs as in every other component. An instance of a prefab can override single fields.
- The editor shows all fields with their attributes. Dragging a script onto an object attaches it.
- Cooking fails if a field is unknown, has the wrong type or is `required` but empty. It warns about `[save]` fields on an object that is not persistent.
- Each entity has at most one script. Use a child object for a second one.

Scripts have different fields, but a component has a fixed size:

```text
component Script {
    script:   ref<wmoge.scripting.Script>;
    values:   array<u64>;           // Changed fields as slots of the VM
    entities: array<entity, 16>;    // Values of all entity fields
}
```

- `values` is a [read-only array](schema.md#read-only-arrays) in the buffer of the region. It is empty if nothing was changed. The [`ComponentFormat`](world.md#compiled-data) of scripts writes it and reports the assets inside.
- **Entities stay in the component**, because each copy of a prefab has its own. A script therefore has at most 16 entity fields, counting each array element.
- The [companion](ecs.md#storage) `ScriptInstance` holds only a handle. Fields, state and stacks are in a pool in the world data.

### Lifetime

| Event | Result |
| --- | --- |
| Region becomes active | Its scripts start when **all** its objects exist, so links are never missing because of loading |
| Prefab is spawned | Its script starts the next time scripts run |
| Entity is destroyed | Script is canceled. `on Exit` does not run, because its objects may be gone as well |
| Region unloads | [Saved fields and state](#saving-and-reloading) are kept, then the script is canceled |

C++ attaches a script with `commands.add(entity, Script{...})`. It starts with its default values. Other values come from a prefab or from a message after the start. A running script cannot be exchanged.

## Screens

A [screen](ui.md#screens) can have its own script. Its layout names the script, so the world opens only the screen:

```text
// scripts/objects/code_door.wgscript
script CodeDoor [id("8d3b7e62-15fa-4c09-b2d8-e0a6c94f5713")];
import "scripts/common/locks.wgscript";

keypad: ref<Screen> [required];
code:   string<8> = "0451";

on Used(event)        { ui.open(keypad); }
on CodeEntered(event) { if (event.code == code) { self.open(); } }
```

```text
// scripts/ui/keypad.wgscript
screen Keypad [id("4c5fd0c8-3a5c-4f0e-9a3c-6b0d6a1c7e52"), world];
import "scripts/common/locks.wgscript";

digits: string<8>;                 // Shown by the layout

command press(digit: i32) {
    digits.append(digit);
    if (digits.length() == 4) {
        send(owner, CodeEntered { code = digits });
        ui.close();
    }
}
command cancel() { ui.close(); }
```

- `command` is called by a widget or an input action. Everything else works as in other scripts, including states and `await`.
- **A screen script changes only its fields**, which the layout shows. `ui.play("shake")` starts an animation of the layout.
- `owner` is the object that opened the screen. There is no `self`.
- `await ui.open(keypad)` waits until the screen closes. It also closes when the opening script leaves its state or is canceled.
- A second argument passes start values as a message, such as `ui.open(keypad, KeypadSetup { length = 6 })`.
- A screen reads [models](ui.md#models) by name, such as `hud.ammo`, and never writes them.

| Header | Can use |
| --- | --- |
| `screen Loading [id]` | Only functions marked `[global]`, such as those for sounds and settings. Has no `owner` and no `send` |
| `screen Keypad [id, world]` | Also the world that opened it |

Using the world without `world` in the header is a compile error. Opening a `world` screen without a world fails.

| Screen | Header | Reason |
| --- | --- | --- |
| Main menu | `world` | It lies over its own small 3D scene, whose camera and objects it can control |
| Pause menu, inventory, keypad | `world` | They belong to the running level |
| Loading screen, error message | Without | They stay open while worlds are replaced |
| Settings | Without | The same screen opens from the main menu and the pause menu |

A screen closes with the world that opened it. C++ can open a `world` screen without an object. `owner` is then empty, and messages to it do nothing.

**Screens run in [`update_ui`](ui.md#order) on real time**, one after another. No system of a world runs then, so they can use it like scripts of the world:

| From a screen | Takes effect |
| --- | --- |
| Native function, such as `inventory.use` | At once, also while the game is paused |
| New or removed entities | At the next `sync` |
| Message to a script of the world | In the next `logic`. While paused, after the game continues |

If a screen script fails, its screen closes and `await ui.open` returns `false`. **A broken screen never leaves the game paused.**

## Execution

`wmoge.scripts` in [`logic`](simulation.md#order-of-a-frame) runs all scripts of a world one after another. Waiting ones cost almost nothing. Inside a script, sequences switch only at `await`, so scripts need no locks.

**Scripts run [alone](ecs.md#exclusive-systems) among the systems of their world**, because native functions can touch any part of it.

| Meanwhile | |
| --- | --- |
| [Rendering](runtime.md#frame) of the previous frame, loading and decompressing assets, sound mixing | Run in parallel |
| Other worlds | Run in parallel |
| Physics and animation of the same world | Run afterwards on all cores |

Scripts therefore only start work. The panel warns if all scripts of a world together need more than 0.5 ms. If this becomes a problem, APIs can declare which data they touch, and other systems can overlap without changes to scripts.

### VM

The VM is a stack of frames whose slots are used as registers. Instructions name slots directly:

```text
// if (distance < 2.0) ...
load_const  r5, 2.0
less_f32    r6, r4, r5
jump_if_not r6, +8
```

| Part | Size | Reason |
| --- | --- | --- |
| Instruction | 32 bit | Holds an operation and three slots |
| Slot | 64 bit | Entities, names and handles of the engine have 64 bits |
| `Vec3`, `Quat` | 2 slots | Native functions calculate with them |
| `object` | 2 slots | Permanent IDs have 128 bits |
| Frame | Up to 256 slots | Slot numbers have 8 bits |

- A script has its fields and one small stack for each running sequence. **Without recursion, the compiler knows the exact size of every stack.** Nothing grows, and there is no garbage collector.
- Code, constants and the table of lines are shared by all instances.
- **Bytecode is compiled offline and checked while loading**: jumps, slots, types of calls. Damaged or malicious packages therefore cannot crash the game.

## Saving and reloading

Both use the same path:

| | Loading a save, returning region | Changed code in Development |
| --- | --- | --- |
| Fields | With `[save]` | All with the same name and type |
| Active state | With `[save_state]` in the header | Always |
| Then | The steps of the state start again with `resumed = true` | The same |

- **No position inside a sequence is saved**, because every change of the code would make it invalid. Without `save_state`, the script starts from its beginning.
- Saved fields can hold numbers, text, names, assets, [persistent objects](world.md#persistent-objects) and structs of these. An ordinary `entity` is a compile error.

**A change to a script never prevents a save from loading:**

| Change | Result with an old save |
| --- | --- |
| Field added | Its default |
| Field removed | Value is skipped |
| Field renamed | Counts as removed and added, unless it has `was` |
| Type changed | Default and a log entry |
| State removed | Script starts from its beginning and logs it |
| Script removed | Its state is skipped |

`scripting` keeps saved values in its own table, addressed by [`ObjectId`](world.md#object-ids), and writes it as the [section](save.md#sections) `wmoge.scripting`.

| Event | Reaction of `script_api` |
| --- | --- |
| Region unloads | Keep the saved fields and state |
| Region loads again | Restore them and start the script as resumed |
| Object is destroyed for good | Delete the entry |

Scripts on objects without an `ObjectId` keep nothing.

## Editor and tools

- Each script is an [asset](asset.md#asset-files) in plain text. `wmoge_script_tool check` prints errors with file, line and column.
- A small VS Code extension offers colors, snippets, a check on save and clickable errors.

## Debugging

The panel `Scripts` exists in Debug and Development:

| View | Shows |
| --- | --- |
| List | All scripts with state, time and failures |
| Script | Fields, which can be edited, and waiting messages |
| Waiting | What each sequence waits for, where and for how long |
| Trace | Last 64 changes of state, calls with values, and messages |

Buttons restart a script or change its state. In the world, each script can show its state above its object.

## Failures

**A failed script stops. The game continues.** Its sequences are canceled, and its fields stay visible for debugging. The world receives `ScriptFailed`, and the game decides what follows, such as loading the last autosave. Development also shows a message on screen.

| Problem | Result |
| --- | --- |
| Error in the code, unknown API, state or field | Cooking fails with file and line |
| Damaged bytecode or missing API | Script does not load, one error |
| Division of integers by zero, wrong index, budget exceeded | Script fails, with its call path in the log |
| Object of a call no longer exists | The call does nothing and returns the default. Warning |
| Awaited action fails | `await` returns `false`, and the script continues |
| Queue of messages is full | The newest is dropped. Warning |
| `emit` without receivers, linked object not loaded | Nothing happens |
| Limit of scripts or sequences reached | `OutOfCapacity`, and the log names the setting |

## Settings

```text
struct ScriptSettings [settings("scripting")] {
    max_scripts:      u32 = 1024;     // Per world
    max_screens:      u32 = 16;       // Open screens with a script
    max_sequences:    u32 = 8;        // Running at the same time per script
    max_instructions: u32 = 10000;    // Per script and frame
}
```

Storage is reserved at startup and with each world. A steady frame allocates nothing from the heap.

## Node graphs

Not part of the first version, but the design allows them. **A graph is another way to write a script**, not a second system. It compiles to the same bytecode and uses the same saves, panel and APIs.

| Node of a behavior tree | Script |
| --- | --- |
| Action | `await nurse.move_to(point)` |
| Result | The `bool` of an `async` function or sequence |
| Sequence | Steps that stop at the first `false` |
| Selector | Steps that stop at the first `true` |
| Parallel | `await all`, `await any` |
| Abort if a condition changes | `await any` of the action and a wait for the condition |
| Subtree | A sequence of a library |
| Group of trees | States |

- Every `async`, `func` and library sequence becomes a node without extra code. Its fields, comments and attributes form its panel.
- Trees wait for events instead of asking every condition in each frame.

Two rules of the first version keep this possible:

1. The compiler has a separate step between text and bytecode. A graph enters there.
2. Errors, trace and waiting points refer to a **place in the source**, which can be a line or a node.

The editor can use the shared [`graph`](../architecture.md#development-and-editor) module. Large trees may need more than 8 running sequences, which is a setting.

## Tests

- Each rule of the language with correct and wrong examples
- `goto`, `all` and `any` cancel exactly what they should
- Random and damaged bytecode never crashes
- Saving and loading in every state, and with changed scripts
- Every `await` ends, also if its object disappears
- Links work in copies of a prefab, across regions and after loading again
- Screens close with their owner, continue during pause and end it after a failure
- No heap allocation in a steady frame

## Delivery

| Milestone | Contents |
| --- | --- |
| M10 | Language, compiler and VM. Then `api` in schemas with generated calls |
| M10 | `script_api` with component, links, events and world functions. Script data |
| M10, after [game UI](ui.md#delivery) | Screens |
| M10 | Panel, reloading, VS Code extension |
| M10, after persistent objects | Saves and regions |
| Later | Node graphs, breakpoints |

Language, compiler and VM need nothing else from M10. APIs for audio, animation and physics arrive with these systems. A facts database and other common parts of games get their own designs as plugins.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Own language | States, `await` and attributes are part of the syntax, and types are checked. Needs a compiler and tools | Lua is proven but has dynamic types, a garbage collector and no attributes for the editor |
| Same style as schemas | One vocabulary for all files. `f32` looks technical to designers | Friendlier names would need a second vocabulary |
| Flat files | Little nesting. Events name their state | Nested blocks show what belongs together but push code to the right |
| Changing the state cancels its work | No forgotten timers or actions | Canceling by hand is flexible but easily forgotten |
| No recursion and no growing memory | Exact sizes, no garbage collector. Lists have fixed limits | A heap per script is more flexible but can grow and stutter |
| Slots as registers | Fewer instructions, and the debugger finds each variable | A pure stack needs a simpler compiler but more instructions |
| 64-bit slots | Every handle fits. Small numbers waste space | 32-bit slots split all handles |
| APIs in schema files and own modules | Systems stay free of scripts, and the compiler needs no DLLs | Registration in C++ needs the running program to compile |
| Screens have their own scripts | Screens work during pause and while worlds are replaced, and level scripts stay small. Scripts run in two places | Logic in level scripts needs a world and stands still during pause |
| Screens can use their world | An inventory reacts during pause. Saves must wait for the UI | Only messages keep both apart but arrive after the pause |
| Scripts run alone | Native functions can be simple. Other systems of the world wait | Declared access allows overlap but complicates each function |
| Links set in the scene, `emit` and `from` | Scripts are reusable, and neither side knows the other. Links are visible only in the scene, so the editor must show them | Names in code are quick to write but tie a script to one place. Sending to a list of targets makes each trigger know its receivers |
| Changed fields in the buffer of the region | No limit and no extra assets. Needs an own editable form | One asset per object needs no new rule but creates many tiny assets |
| Import paths start at `assets/` | Same form in every script and in [roots files](asset.md#packages). Moving a script changes nothing, moving a library changes its imports | Paths relative to the file are shorter but break when either file moves. IDs survive moving but cannot be read or typed |
| Libraries compiled into scripts | No wrong versions at runtime. Some code exists several times | Shared code saves memory but must be loaded and matched |
| Saving the state, not the position | Saves survive changes of the code. States must handle `resumed` | Saving the whole VM continues exactly but breaks with each change |
| No replaceable backend | One language to support. Another one would need its own module | A general contract limits the language to what all backends share |
