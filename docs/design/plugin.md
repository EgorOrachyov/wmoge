# Plugins

[Architecture](../architecture.md#plugins) · [Dependency injection](di.md) · [Platform](platform.md) · [Build system](build-system.md#06-plugins-and-executables)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`plugin` is one L1 runtime module under `engine/code/runtime/plugin/`. It depends publicly on `core` and `di`, and privately on `platform` for loading libraries. It resolves the selected plugins, loads and checks them, and runs their registration. Public headers live under `include/wmoge/plugin/` and use namespace `wmoge::plugin`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `plugin_desc.hpp` | `PluginDesc`, `WG_PLUGIN` | What a plugin exports |
| `plugin_context.hpp` | `PluginContext` | What a plugin receives during registration |
| `plugin_manager.hpp` | `PluginManager` | Resolution, loading, checks and registration order |

| Concern | Owner |
| --- | --- |
| Reading `.wgplugin` and `.wgame`, selecting plugins, finding their files | `app` |
| Typed settings | [`config`](config.md) |
| Plugin content and its namespace | `io`, `asset` |
| Service order, startup and shutdown | [`di`](di.md#lifecycle) |

The module never reads YAML. A plugin includes only `plugin_desc.hpp` and `plugin_context.hpp`, so it gains no dependency on `platform`.

Exclude native mods, hot reload, unloading and optional plugin dependencies.

## Plugin definition

A plugin has one unique name, such as `rhi_vulkan`, which its CMake target, library, entry point and `.wgplugin` share. Its optional [development part](#development-parts) is a separate entry with the suffix `_dev`.

**Every plugin states its dependencies in both builds.**

| Linkage | Source of dependencies | How they arrive |
| --- | --- | --- |
| Static | `wmoge_add_plugin()` in CMake | Table generated for the executable |
| Shared | `.wgplugin` | Read by the application before any library is loaded |

The author writes the list twice. A build step compares both and fails if they differ. It also compares name, domain and modules, then copies the `.wgplugin` beside the library.

**Programs without project files use the generated table in both builds.** `wmoge_select_plugins(<target> <plugin>...)` generates `get_plugin_table()` for one executable. In shared builds the table holds library paths relative to the executable instead of entry points. Samples and small tools use it.

### Descriptor file

```yaml
type: wmoge.project.PluginFile
version: 1
data:
  name: encounters_dev
  version: 0.1.0
  domain: Dev                # Runtime by default
  platforms: [Windows]       # All by default
  dependencies: [encounters]
  modules: [encounter_tools]
  content_namespace: ""      # Empty without content
```

The development module `project` owns this schema. The tool `wmoge_plugin_checker` runs the build step.

### Descriptor

```cpp
struct PluginDesc {
    u32         layout_version = PLUGIN_LAYOUT_VERSION; // Always first
    const char* build_id       = WG_BUILD_ID;
    const char* name           = nullptr;
    Status (*register_types)(PluginContext& context)    = nullptr;
    Status (*register_services)(PluginContext& context) = nullptr;
};

// rhi_vulkan_plugin.cpp
WG_PLUGIN(rhi_vulkan, .register_services = &rhi_vulkan::register_plugin_services);
```

- `WG_PLUGIN` defines a C function named after the plugin, such as `wmoge_plugin_rhi_vulkan`, that returns the descriptor. Unique names let several plugins link into one executable.
- Read `layout_version` before any other field. Raise it whenever the structure changes.
- The descriptor contains only constant data and function pointers. Plugins have no static constructors.

### Build compatibility

Engine and plugins share C++ interfaces, so `build_id` must match exactly. It is a generated string in `config.hpp`.

| Part | Example |
| --- | --- |
| Compiler, version and architecture | `msvc-19.44-x64` |
| Configuration and linkage | `development-shared` |
| Options that change layouts or code | SIMD, profiling |
| ABI revision, raised by hand | `3` |
| Git commit, only in distributed SDK builds | `bb88c3aa5` |

**Local builds omit the commit.** The string reaches every source file through a header, so each commit would otherwise rebuild everything. A local source tree stays consistent through the build system.

## Startup

```mermaid
flowchart LR
    Resolve[Resolve and sort] --> Load[Load and check each]
    Load --> Types[register_types]
    Types --> Settings[Application reads settings]
    Settings --> Services[register_services]
    Services --> DI[Build services]
```

1. **Resolve.** The application passes all available plugins and the selected names. Add transitive dependencies, then sort dependencies before dependents, breaking ties by selection order. Report unknown names, duplicates and cycles.
2. **Load and check.** For each plugin in order, load the library or use the static table, then compare layout version, build ID and name. **Check each plugin before loading the next.** An outdated dependency then produces a clear error instead of a missing symbol in its dependent.
3. **Register types.** Every plugin adds its [schema types](schema.md#tables-and-registration).
4. **Read settings.** The application [applies all settings layers](config.md#startup), including the settings of plugins. Bad lines are logged and do not stop startup.
5. **Register services.** Every plugin adds its services with its settings. [DI](di.md#registration) copies the settings here, so they must exist by now.
6. **Build services.** The application constructs and initializes the service graph.

Engine modules run before plugins in steps 3 and 5. **Any failure stops startup.** Resolution reports all independent problems at once. Everything runs on the main thread.

```cpp
plugin::PluginManager plugins(allocator);
WG_TRY(plugins.load({.available = available, .selected = selected}));

plugin::PluginContext context(services);
context.offer(type_registry);
WG_TRY(plugins.register_types(context));

WG_TRY(settings.initialize(type_registry));
apply_settings_layers(settings); // Game file, player file, command line
context.offer(settings);
WG_TRY(plugins.register_services(context));
```

## Development parts

A runtime plugin such as `encounters` contains what the game needs. Its development part `encounters_dev` depends on it and adds what only tools need, such as [asset types, importers, processors](asset.md#extensions) and the editable form of components. Plugins without a runtime part, such as `mesh_importer`, use the domain `Dev` and need no suffix.

**A project lists only `encounters`.** Programs with development modules add the development part of every selected plugin and of its dependencies, if it exists. The [cooked project](app.md#project) leaves out plugins of the domains `Dev` and `Editor`, so Shipping never looks for them.

| Program | Loads | Calls |
| --- | --- | --- |
| Asset tool | Development parts and development-only plugins, with their dependencies | `register_types` |
| Launcher in Development, editor | All selected plugins with their development parts. The editor adds those of the domain `Editor` | Both functions |
| Shipping | Runtime plugins | Both functions |

The asset tool also offers the type registry, because the runtime parts register their schemas there. It registers and builds no services of plugins. Cooking therefore starts no graphics backend or gameplay code and works on a build server.

```cpp
Status register_types(plugin::PluginContext& context) {
    if (auto* assets = context.find<cooking::AssetRegistry>()) {
        WG_TRY(assets->add_type<EncounterSource>("wgencounter"));
        WG_TRY(assets->add_importer<EncounterImporter>());
        WG_TRY(assets->add_processor<EncounterSource, EncounterProcessor>());
    }
    if (auto* components = context.find<scene_tools::ComponentRegistry>()) {
        WG_TRY(components->add<SpawnerSource, WaveSource>());
    }
    return {};
}
```

A missing registry is not an error, because the same plugin also runs in programs that do not cook.

## Registration context

| Member | Meaning |
| --- | --- |
| `services()` | The `di::ServiceRegistry` of the application |
| `find<T>()` | An object offered by the application, or null |
| `offer(object)` | Called by the application to lend an object for the duration of registration |

`find` uses the [service identity](di.md#service-identity) of the type. This keeps `plugin` independent of higher layers such as `schema` and `config`.

**Offer only what must exist before DI.** This means the type registry, the settings and, in programs that cook, the registries for [asset types and components](asset.md#extensions). If a plugin cannot work without an object, it returns an error. Otherwise it continues without the feature.

A plugin defines its settings in a schema and reads them with `context.find<config::Settings>()->get<T>()`. Every field has a default, so a plugin needs no settings file.

Everything else goes through DI. A plugin that adds ECS components or systems registers a service that receives the matching registry and fills it in `initialize`. The plugin must also `require` this service. DI skips services that nobody needs, so the contribution would otherwise be missing without an error.

```cpp
Status register_services(PluginContext& context) {
    di::ServiceRegistry& services = context.services();
    services.bind<EncounterSystems>().to_self().with<ecs::Registry>().lifecycle();
    services.require<EncounterSystems>();
    return {};
}
```

Two plugins that bind the same service, such as two graphics backends, already fail in [DI](di.md#registration). The descriptor needs no list of exclusive features.

### No plugin startup and shutdown functions

**Use a DI service for setup and cleanup.** If a library such as Jolt needs global setup, bind a small service for it and let the backend depend on it. DI then starts it first, stops it last and cleans up if startup fails.

Separate functions would run either before DI, without any service, or after it, too late for global setup. They would also form a second cleanup order that must agree with DI.

## Lifetime

**Plugin libraries stay loaded until the process exits**, including those that failed a check. Tracy, log messages and memory labels may point to text inside them until the very end, and leak reports need their symbols. Call [`DynamicLibrary::keep_loaded()`](platform.md#process-services) right after loading.

- `PluginManager` can be destroyed after registration. Its memory comes from the supplied allocator.
- DI shuts services down before anything else ends, so plugins need no cleanup of their own.
- Windows locks loaded files. Rebuilding a plugin requires closing the program.

## Libraries

- Place libraries under `bin/plugins/<domain>/` as defined by the [build system](build-system.md#06-plugins-and-executables). The application passes absolute paths.
- List YAML files with [system groups](runtime.md#system-groups) as `RUNTIME_FILES runtime/groups/<file>.yaml`. The build copies them to `plugins/<domain>/<plugin>/`.
- A plugin may link to the public library of another plugin in a different folder. Loading dependencies first lets the OS find the library that is already loaded. Verify this on Linux and macOS when the first such plugin exists.
- Defer signatures for plugin files. The final Shipping game is one executable and loads none.

## Code, content and user packages

Only compiled code can add [schemas](schema.md#language), because a new type needs generated C++. **The set of types is fixed when the game is built.**

| Level | May contain | New schemas |
| --- | --- | --- |
| Engine and plugins | C++ modules, backends, components, systems, asset types | Yes |
| Native game module | The same, owned by one game | Yes |
| Game project | Scenes, materials, graphs, scripts, textures, meshes, settings | No |
| User packages (mods) | Scripts, script data, material instances, textures, meshes, scenes | No |

A game module uses the same descriptor as a plugin and registers after all plugins.

**Native mods are not supported.** They would run with full access to the player's system and need an exact build match. The [asset design](../architecture.md#user-packages) covers user packages.

## Failures

| Problem | Result |
| --- | --- |
| Unknown plugin or missing library | `NotFound` |
| Duplicate name, dependency cycle, missing entry point, different name | `InvalidArgument` |
| Different layout version or build ID | `VersionMismatch` |
| The OS cannot load the library | Status of `DynamicLibrary` |
| Registration fails | Status of the plugin |

Log the plugin, its path, the expected and found values, and the chain of dependents that selected it.

## Delivery

Development parts follow with [plugins in the asset tool](asset.md#delivery).

The triangle sample of M05 links `rhi_vulkan` directly and calls its registration function. It needs `wmoge_add_plugin()` in CMake but not this module. Implement `plugin` in M04 together with `app`, then add the descriptor to `rhi_vulkan`. The plugin creates the device from its settings in the section `rhi_vulkan`.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Own L1 module | Plugins depend only on low layers. Tools can load plugins without `app` | Inside `app`, every plugin would depend on L4 |
| Dependencies from CMake or `.wgplugin` | The order is known before loading, and Shipping reads no YAML. Written twice and checked | Dependencies inside the library are known only after loading it |
| Two registration steps | Plugin settings can use plugin types | One callback cannot register types before settings are read and services after |
| `find<T>` for objects before DI | `plugin` stays independent of higher layers. Absence appears at runtime | Typed members would make `plugin` depend on `schema` and `config` |
| Tool registries in `register_types` | The asset tool needs no services of plugins and starts no backend. Importers and processors cannot depend on services | Contributing through DI services would force the asset tool to provide everything that any plugin requires |
| Development parts added automatically | Projects list a plugin once, and Shipping never sees tool code | Listing both is explicit but easy to forget and has to be filtered for Shipping |
| No startup and shutdown functions | DI already orders setup, cleanup and failure. Adding them later only raises the layout version | Optional functions create a second lifecycle beside DI |
| Libraries stay loaded | Pointers into plugins never dangle. Memory is returned only at exit | Unloading requires proof that nothing refers to the library |
| Exact build ID | Detects most mismatches at startup. Local source changes rely on the build system | A stable C interface would hide C++ types and cost far more work |
| No native mods | Safe for players and no public binary interface to maintain. Mods cannot add engine features | Native mods are more powerful but unsafe and break with every build |

## References

- [Dynamic-link library search order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)
