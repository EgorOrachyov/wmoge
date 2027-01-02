# Saves

[Architecture](../architecture.md#worlds-and-scenes) · [World](world.md#persistent-objects) · [Schema](schema.md) · [IO](io.md#safe-writes) · [Compression](compression.md) · [App](app.md#serious-errors)

**Status** — Approved design, implemented except for the [section of `world`](#delivery). See [decisions](#decisions).

## Scope and dependencies

`save` writes and reads save games. It is a small L2 runtime module under `engine/runtime/save/` with the namespace `wmoge::save`. It depends on `core`, `di`, `io`, `jobs`, `compression`, `schema`, `serialization` and `config`.

The module owns the file format, slots, autosaves and background work. **It knows neither worlds nor facts nor scripts.** Each system contributes its own [section](#sections).

| Requirement | Consequence |
| --- | --- |
| **Autosaves are not noticeable** | The frame only copies data. Everything else runs in the background |
| **Saves survive game updates** | Fields are found by name, and new ones get defaults |
| Only marked state is saved | Small files that depend on few details of the game |

Player options have [their own file](config.md#saving). Recovery copies of editor documents belong to the editor.

## Contents

| Section | Contents | Owner |
| --- | --- | --- |
| Header | Game, build, date, play time, scene, title of the slot | `save` |
| `wmoge.world` | Scene, clock, region requests, [state of persistent objects](world.md#world-state), IDs of destroyed ones | `world` |
| `wmoge.scripting` | [Marked fields and active states of scripts](scripting.md#saving-and-reloading) | `scripting` |
| Others | Facts, quests, inventory, statistics | Game plugins |

One world per save is enough. The game chooses it with `saved = true` in its description.

Not saved: animation, physics velocity, decisions of enemies, effects, running sequences and everything unmarked.

## Marking fields

```text
component Door {
    open:  bool [save];
    speed: f32 = 1.5;
}
```

The attribute [`save`](schema.md#attributes) is allowed on fields of components and structs. In components, it has an effect only on [persistent objects](world.md#persistent-objects).

- Numbers, `bool`, enums, flags, `string_id`, math types, `ref` and `object` can be saved, as well as optional values, arrays and structs of them. Structs outside components can also save `string`.
- A marked struct is saved with all its fields.
- **`entity` cannot be saved**, because it is valid only while the world runs. Use `object`. The schema compiler reports this as an error.
- For each type with marked fields, the compiler generates a **save table** with name hashes, old names from `was`, types and offsets. Shipping contains it.

## File format

Files use the extension `.wgsave`. They consist of a small uncompressed header, a list of sections and their compressed blocks.

| Part | Contents |
| --- | --- |
| Header | Magic value, format version, save number, metadata for the menu, checksum |
| Section list | Name hash, version, position, stored and original size, checksum |
| Section data | Independent [LZ4 blocks](compression.md#using-blocks) |

Schema data inside a section stores **each field with the hash of its name and its type**. Enums are stored as the hash of the value name, so their order may change. Data is little-endian and identical on all platforms.

- A block that does not shrink is stored without compression. Offsets and sizes are checked before anything is allocated, so damaged files cannot request more than 1 GiB.
- **All marked fields are written, even those equal to their default.** Later balance changes then do not alter an old save.
- Data of unloaded regions already has this form in memory, so unloading and saving share their code.
- Checksums detect damage, not deliberate changes by players.

## Saving

```cpp
save_system.request_autosave();
save_system.request_save("slot_1"_sv, {.title = "Hospital, basement"});

save::SaveBlock block = save_system.block();      // Held while a sequence plays
```

| Step | Where | Work |
| --- | --- | --- |
| Capture | After all [system lists](runtime.md#frame) of a frame | Copy marked fields of all sections into prepared memory |
| Encode | Background | Add names and types |
| Compress, checksum | Background | Fill the final buffer |
| Write | IO thread | Replace the file [durably](io.md#safe-writes) |

**Capture is the only work during a frame. Its target is at most 0.5 ms** on the reference hardware. Confirm this by measurement during implementation, together with frame times during encoding and writing.

- All sections are captured at the same moment. Otherwise, a key could be in the inventory and the chest at once.
- `world` copies its chunks in parallel jobs. An estimate: 2,000 persistent objects with 100 bytes each are 200 KB.
- State of unloaded regions is not copied. The save refers to the finished entries, which never change.
- Capture memory is one fixed block reserved at startup, 8 MiB by default. Loading uses the same block for structs, strings and arrays. One block keeps arrays reachable by the relative offsets of cooked data.
- The capture stores the IDs of referenced assets, because an asset may be unloaded before the encoding. The program supplies the translation with `SaveAssets`, so `save` does not depend on `asset`.
- **An autosave waits for a frame in which no region adds entities**, so the two costs never meet. `world` calls `defer_autosave()` in such frames.
- The game never waits for the disk.

The frame file of a program with saves lists two jobs after the simulation and [`update_ui`](ui.md#order): `update_saves` on the main thread collects results and starts waiting work, then `capture_save` captures all sections in parallel. Both are registered by `SaveSystem`.

| Situation | Behavior |
| --- | --- |
| Autosave while a `SaveBlock` exists | Waits until the last one is released |
| Manual save while a `SaveBlock` exists or a file is opened | Rejected at once, so the menu can show the reason |
| `open` while a save runs | Waits for it and for manual saves requested before, also if they create the slot |
| Request while another save is written | Waits. A newer request for the same slot, or a newer autosave, replaces the waiting one |
| Writing fails, for example on a full disk | The old file remains. `get_status()` reports it |

The game holds a `SaveBlock` during [sequences](world.md#scripted-sequences), and can do so during fights.

### Autosaves

| Setting | Default | Meaning |
| --- | --- | --- |
| `save.autosave_count` | 3 | Files in rotation. 0 turns autosaves off |
| `save.autosave_interval` | 300 s | Time since the last save of any kind. 0 turns the timer off |

Files are named `autosave_1.wgsave` and so on. Each autosave replaces a damaged file or otherwise the oldest. The project sets the defaults, and a game can offer the interval as a player option.

The timer starts with the first `load()` or `reset()`, so the main menu never saves.

The game should also request autosaves at good moments, such as after a door, after a sequence or when a quest advances. The timer is only a safety net.

## Loading

```cpp
save_system.open("slot_1"_sv);                    // Read and check in the background

// In a later frame, when get_status() reports success
worlds.destroy(old_world);
WG_TRY(save_system.load());                       // Decode all sections
const WorldHandle world = worlds.create({.definition = game_definition, .from_save = true});
```

The game performs these steps behind a loading screen:

1. `open` reads and checks the file in the background. **If it is damaged, the running game stays unchanged.**
2. Destroy the old world, so two worlds never need memory at the same time.
3. `load` decodes all sections. Facts and script data are complete before any object appears.
4. Create the world. It loads the saved scene and requests its regions. Objects appear directly in their saved state.
5. Continue when all requested regions are active.

**Every load creates a new world.** The running one is never set back, so nothing of the old state remains.

A new game calls `reset()`, which returns all sections to their initial state.

The menu lists slots by reading only headers. This happens at startup, and later saves update the list. "Continue", `open_newest()`, uses the newest valid save by save number, not by the clock. Damaged files are logged and skipped, and the next newest is used.

`SaveSystemDesc::max_slots` limits manual saves, 128 by default. Autosaves do not count, so they never displace one.

After a [serious error](app.md#serious-errors), the game can write to a separate slot named `recovery`, unless a `SaveBlock` exists.

## Sections

```cpp
class SaveSection {
public:
    virtual ~SaveSection() = default;

    virtual StringView get_name() const    = 0;                                      // "game.facts"
    virtual u32        get_version() const = 0;

    virtual void   capture(SaveSnapshot& snapshot)                          = 0;     // Frame job, copy only
    virtual Status encode(const SaveSnapshot& snapshot, SaveWriter& writer) = 0;     // Background
    virtual Status decode(SaveReader& reader, u32 version)                  = 0;     // While loading
    virtual void   reset()                                                  = 0;     // No data in this save
};
```

- Engine modules, scripting and plugins use the same interface. They add sections during initialization and remove them in `shutdown()`. Names must be unique. Different sections may be captured at the same time.
- `SaveWriter` stores a schema struct in one call, using its save table. It also accepts named values and bytes for custom formats.
- `capture` must not encode, wait or read files. `encode` may use only the snapshot, because the game continues to run.
- Sections must not depend on the order in which they are decoded.
- If a save lacks a section, for example because a plugin is new, `reset` gives it its initial state.
- A section without an owner is logged and skipped. It is lost with the next save.
- If decoding fails, the load fails. The game stays in the menu.

## Compatibility

**After a game is released, every newer version must load its saves.** There are no migration functions. Until the release, saves may become unusable.

| Change | Result with an old save |
| --- | --- |
| Field, fact, enemy or region added | Starts with its default, or as in the scene file |
| Field removed | Skipped |
| Field renamed with `was` | Found |
| Field type changed so that every old value fits, such as `u8` to `u32` | Converted |
| Other type change | Value from the scene or prefab, and a log entry |
| Persistent object removed | Its state is skipped |
| Save from a newer game version | Rejected with `VersionMismatch`, for example after returning to an older build |

Authors follow these rules after release:

- Never change the meaning of a field. Add a new one instead.
- Never reuse the ID of a deleted node.
- **Do not move a persistent object to another file**, because its [ID](world.md#object-ids) would change and its state would be lost.
- Custom sections must read all their released versions.
- If an update moves walls or floors, a saved position may be inside them. The game moves the object to the nearest valid point.

## Failures

| Problem | Result |
| --- | --- |
| Slot does not exist | `NotFound` |
| Damaged header, list or section | `CorruptData` |
| Unknown format version or newer game | `VersionMismatch` |
| Manual save while saving is blocked | `AccessDenied` |
| Capture memory exhausted | The save fails with `OutOfMemory`, and the game continues |
| Reference to an asset that no longer exists | Null and a log entry |

## Threading

`SaveSystem` is a service used from the main thread. Capture runs while no system of the world runs. Encoding, compression and checksums are [background tasks](jobs.md#background-tasks) of low priority. Only one save is written at a time. `shutdown()` waits for it.

## Delivery

1. Save tables, `SaveWriter`, `SaveReader`, file format.
2. Sections, slots, manual saves and loading.
3. World section, together with persistent objects.
4. Autosaves with rotation and timer, measurement of the capture.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Separate module | The Facts DB and scripting can save without knowing `world` | Inside `world` there is one module less, but others would depend on it |
| Copy first, encode later | The frame stays short. Needs memory for the copy | Encoding at once needs no copy but stutters. Spreading it over frames mixes different moments |
| Fields by name | Survive updates. Files are larger than raw data | Raw blocks are faster but break with each change |
| Guaranteed compatibility without migration | Few simple rules and no old code. Some changes are not possible | Migration functions allow everything but must be written and tested for each version |
| All marked fields are written | Later defaults do not change old saves | Writing only changes is smaller but depends on the current defaults |
| Load into a new world | No leftovers. Needs a loading screen | Setting back the running world is faster but error-prone |
| No saving during a sequence | Animations and cameras need no saved state. Players may repeat a sequence | Saving at every moment is convenient but fragile |
| Rotating autosaves instead of backup copies | One damaged file loses only a few minutes. Several files per game | A backup per slot doubles the files |
