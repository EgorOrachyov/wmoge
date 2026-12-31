# Scripting

[Architecture](../architecture.md#product-structure) · [World](world.md) · [Saves](save.md) · [ECS](ecs.md) · [Asset](asset.md#files) · [Plugins](plugin.md)

**Status** — Collected decisions and ideas. The scripting design is still due and needs approval before implementation.

## Decided

| Topic | Decision |
| --- | --- |
| Ownership | `scripting` owns script code and script data. Both are files of the scripting system |
| Data types | Script data types are defined in the script language, not in [schemas](schema.md#scope-and-dependencies). Content-only games and user packages can add their own |
| Files | `.wgscript` for code, `.wgdata` reserved for data |
| Execution | Scripts are compiled to bytecode offline. Scripts can wait, and a failed one stops without crashing the game |
| Separation from `world` | [`world`](world.md) knows nothing about scripts and has no hook for them |
| Start | A script runs from its beginning by default, also after loading a save |
| Saved state | Only variables marked explicitly. No instruction position, call stack or other state of the VM |

## Saved variables

A script that should continue its work marks the variables it needs. After loading, it starts from the beginning, learns that it was resumed, and uses these values to reach the right place.

The syntax below is only an illustration:

```text
save var stage = "search";
save var time_left = 10.0;
var lamp_flicker = 0.3;              // Not saved

on start(resumed) {
    if (resumed) { restore_lights(stage); }

    if (stage == "search") {
        wait_for_key();
        stage = "escape";
    }
    if (stage == "escape") {
        while (time_left > 0) { wait(1.0); time_left -= 1.0; }
        open_exit();
        stage = "done";
    }
}
```

- `resumed` is true if saved values were restored, both after loading a game and when a region returns.
- The author of the script decides what happens then. Simple scripts mark nothing and need to know none of this.
- Marked variables can hold numbers, text, names, assets and [persistent objects](world.md#persistent-objects). An ordinary entity cannot be saved. The script compiler reports this as an error.

### Changes to scripts

**A change to a script must never prevent a save from loading.**

| Change | Result with an old save |
| --- | --- |
| Code changed | No effect |
| Variable added | Initial value |
| Variable removed | Its value is skipped |
| Variable renamed | Counts as removed and added, so the value is lost |
| Type changed | Initial value and a log entry |
| Script removed | Its state is skipped |

Name stages with text instead of numbers, and handle a name that no longer exists, for example by starting the stage again.

### Scripts on objects

`scripting` keeps saved variables in its own table, addressed by [`ObjectId`](world.md#object-ids). It uses only what `ecs` and `world` offer to everyone.

| Event | Reaction |
| --- | --- |
| Region unloads | The script component is reported as [removed](ecs.md#structural-changes). Keep the marked variables in the table |
| Region loads again | A new entity with script and `ObjectId` appears. Restore its variables and start the script as resumed |
| Object is destroyed for good | `get_object_status` returns `Destroyed`. Delete the entry |
| Game is saved | The [save section](save.md#sections) of scripting writes the table and global variables |

- Scripts on objects without an `ObjectId` keep nothing.
- `scripting` is independent of ECS. The systems that connect both belong to [`simulation`](simulation.md). They run [once per frame](runtime.md#system-lists) in `logic`.

## Ideas

Nothing here is decided.

- **Sequences.** Scripts control [plot sequences](world.md#scripted-sequences): request regions, place characters, wait for events and write facts.
- **Waiting.** Wait for time, messages, facts, the state of a region or the status of an object.
- **Facts DB.** A C++ plugin with named values such as `met_anna`. Scripts read, write and wait for them. It has its own [save section](save.md#sections) and survives a change of scene.
- **Continuing in the middle of a function.** Considered and set aside, because a saved position becomes invalid with every change of the code. Marked variables cover the need with simple rules.

## Open questions

- Language and syntax, own VM or Lua
- Format and editing of script data, handling of changed data types
- Bindings to components, properties and functions, preferably generated
- Limits for time and memory per script
- Debugging, and changing scripts while the game runs
- Restrictions for scripts in [user packages](../architecture.md#user-packages)
