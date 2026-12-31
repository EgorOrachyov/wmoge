# Configuration

[Architecture](../architecture.md#application-composition) · [Schema](schema.md) · [Plugins](plugin.md) · [IO](io.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`config` is one small L2 runtime module under `engine/code/runtime/config/`. It holds typed settings, reads them from simple text and saves the options of the player. [Save games](save.md) are separate. It depends on `core`, `di`, `io` and `schema`, and on `platform` for the UTF-8 check. Public headers live under `include/wmoge/config/` and use namespace `wmoge::config`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `settings.hpp` | `Settings` | Values of all settings types |
| `settings_store.hpp` | `SettingsStore` service | Saves player options |
| `line_reader.hpp`, `player_file.hpp` | `LineReader`, `PlayerFile` | Reading lines and saving a file in the background, shared with [`input`](input.md#file-of-the-player) |
| `config_services.hpp` | — | [Service declaration and registration](di.md#module-integration) |

**Settings are simple named values.** The plugin selection stays in `.wgame`, job graphs in their [YAML files](jobs.md), changed keys in the [file of `input`](input.md#file-of-the-player), and larger data in assets. Exclude arrays, nested structs, optional values and references.

## Defining settings

A settings type is a [schema](schema.md) struct with a section name.

```text
struct RendererSettings [settings("render")] {
    shadow_quality: Quality = High [user];
    vsync:          bool = true [user];
    render_scale:   f32 = 1.0 [range(0.5, 2), user, live];
    max_lights:     u32 = 4096;
}
```

| Allowed type | Text form |
| --- | --- |
| `bool` | `true`, `false` |
| Integers | Decimal, such as `4096` or `-1` |
| `f32`, `f64` | Decimal, such as `0.75` |
| Enums | Name as written in the schema, such as `High` |
| `string<N>` | UTF-8 text of at most `N` bytes, stored in a `FixedString<N>` |

- `settings` names the section. It must be unique. Plugins use their own name.
- `user` marks fields that players may change. All others belong to the game.
- `live` marks fields that take effect [while running](#live-settings).
- Every field has a default, either given or zero. Limits come from the usual [attributes](schema.md#attributes).

The runtime needs names in every build. Generate a **settings table** with section, field names, types, offsets, limits, enum names and the marks `user` and `live`. It is a few kilobytes and is the only field description in Shipping.

## File format

```text
# config/game.cfg
window.title = Night Shift
render.max_lights = 8192
render.shadow_quality = Medium
```

- Each line holds one `section.field = value`. Empty lines and lines that start with `#` are ignored.
- Remove spaces around names and values. A value ends with the line, so text needs no quotes or escapes and cannot contain line breaks.
- Names are case-sensitive. The last of several lines for one field wins.
- Files are UTF-8 with an optional byte order mark. Accept both kinds of line endings.
- Number parsing and writing ignore the system language. Written numbers read back as the same value.

**One parser serves files and the command line**, in every build. `--set render.vsync=false` uses the same form.

## Layers

Later layers replace individual fields of earlier ones.

| Layer | Source | May set |
| --- | --- | --- |
| 1. Defaults | Schema | All fields |
| 2. Game | `project:/config/game.cfg` | All fields |
| 3. Player | `user:/settings.cfg` | `user` fields |
| 4. Command line | `--set` | All fields in Debug and Development, `user` fields in Shipping |

Engine and plugins need no default files, because their defaults are in their schemas. All files are optional.

**A bad line never stops the program.** Log it with file and line, and keep the value of the earlier layer. This covers unknown names, invalid or out-of-range values and fields that a layer may not set. An unreadable file counts as empty. These messages are warnings, which Shipping leaves out like all others.

Shipping reads `game.cfg` as an ordinary file next to the game, so players can see and edit it. It can move into a package later.

## Startup

Services receive settings while they are registered, so settings must be complete before [DI](di.md) builds anything.

1. The application creates the [`FileSystem`](io.md#files-and-blocking-operations) during bootstrap and adds its roots. It later binds this object with `to_instance`, and `AsyncIo` receives it like any other service.
2. It reads the project descriptor and loads the plugins.
3. Modules and [plugins](plugin.md#startup) register their types, including settings types.
4. `Settings` creates all values with their defaults. The application reads the files and applies each layer.
5. Modules and plugins register services with their settings.

```cpp
config::Settings settings(allocator);
WG_TRY(settings.initialize(type_registry));
settings.apply(config::Layer::Game, game_text, "project:/config/game.cfg");
settings.apply(config::Layer::Player, player_text, "user:/settings.cfg");
settings.apply_command_line(command_line.arguments());

render::register_services(services, settings.get<RendererSettings>());
```

`apply` receives text, so `Settings` works without files in tests and tools. `get<T>()` returns a `const T&` and always succeeds for a registered type. Asking for an unregistered type is fatal.

Plugins call `context.find<config::Settings>()` and then use `get` in the same way.

## Changing settings

Services copy their settings at startup, except for [live](#live-settings) fields. There are no change notifications, so nothing changes unexpectedly during a frame.

```cpp
// Options menu
RendererSettings options = settings.get<RendererSettings>();
options.vsync = false;

renderer.set_vsync(options.vsync);
settings_store.store(options);
```

1. The menu asks the owning service to apply the change, unless the field is [live](#live-settings). The service offers a function for everything that can change while running. Other options take effect after a restart, and the menu says so.
2. `store` compares the struct with the current values and accepts changed `user` fields. It checks limits and returns `InvalidArgument` without changing anything if one is violated or another field differs.
3. `save()` writes the file. Call it when the player confirms or leaves the menu.

Use `Settings` and `SettingsStore` from the main thread after startup, and call `store` only between frames. Only live fields may be read elsewhere.

### Live settings

A `live` field takes effect as soon as it changes. The [debug UI](debug-ui.md) can edit it, and an options menu only needs `store`.

```text
struct RendererSettings [settings("render")] {
    render_scale: f32 = 1.0 [range(0.5, 2), user, live];
    max_lights:   u32 = 4096;                             // Needs a restart
}
```

- **The mark is a promise that the code reads the field each time it needs the value.** The compiler cannot check this. A service receives a pointer to its settings, such as `{.settings = &settings.get<RendererSettings>()}`. It stays valid, because `Settings` outlives all services and never moves its values.
- Code that derives something from a field, such as the size of a buffer, compares it with the value it last used.
- Values change only between frames or in [`begin_frame`](debug-ui.md#values-that-can-change). Frame jobs read them freely. **Background tasks use a copy.**
- `live` fits `bool`, enums and numbers. Numbers also need both limits.
- The debug UI lists all settings, with other fields as read-only. Its changes are treated like those of the command line and are never saved as options of the player. This function exists only in Debug and Development.

### Saving

- **Write only options that the player changed and that differ from the game's value.** New defaults then still reach every untouched option.
- Never save values from the command line. An option set there counts as a player change only when the menu changes it again.
- Write the whole file through asynchronous, [durable replacement](io.md#safe-writes). A crash leaves the old or the new file.
- `SettingsStore` has one text buffer sized at startup from the settings table. If `save()` is called during a write, write once more afterwards. Call `update()` once per frame to collect the result and start that second write. It also tries again if `io` had no free request slot.
- Text must survive a line of the file. `store` therefore rejects line breaks and spaces at either end.
- `shutdown()` waits for a running write and performs an outstanding one.
- Log a failed save and keep the values for the session. The menu can query the result with `get_save_status()`.
- Lines with unknown names disappear at the next save.

## Ownership and constraints

| Concern | Contract |
| --- | --- |
| Lifetime | The application owns `Settings` and lends it to DI. It outlives all services |
| Memory | One block at startup with the game, player and current values of all types. No allocation afterwards |
| Threads | Load during startup on one thread. Frame jobs may read [live](#live-settings) fields. Everything else uses its own copy |
| Size | A settings file is at most 1 MiB. Ignore a larger one with an error |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| One text format for all settings | One small parser, the same code in every build and no cooking. Settings cannot contain arrays or nested data | YAML with cooked files supports any type but needs two paths and development modules |
| Text for player options | Survives game updates, can be repaired by hand and helps with bug reports | Binary structs break with every layout change. Binary names and values need the same lookup without being readable |
| Few primitive types | Trivial to parse, store and show in a menu | Full schema types need a real parser and allocation |
| Bad lines are ignored with a log entry | The game always starts. A mistake in `game.cfg` can go unnoticed if nobody reads the log | Stopping is stricter but lets a damaged options file block the game |
| No change notifications | Clear order and no hidden work. Services read live fields directly, and the menu calls them for all others | Callbacks are convenient but run at unclear times and need lifetime rules |
| `FileSystem` created before DI | Descriptors, plugins and settings can be read during bootstrap. `io` needs a registration that accepts an existing object | A separate bootstrap file reader would duplicate paths and errors |
| Readable `game.cfg` in Shipping | No extra step for the game. Players can change limits, which is acceptable in single-player games | Embedding or packing hides it but adds a build step |
