# Assets

[Architecture](../architecture.md#content-pipeline) · [Schema](schema.md) · [Serialization](serialization.md) · [IO](io.md) · [Compression](compression.md) · [Jobs](jobs.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

Assets are the content of a game, such as textures, meshes, materials and scenes. Authors edit asset files. Tools cook them into compact data, and the runtime loads this data from packages.

| Part | Location | Responsibility |
| --- | --- | --- |
| `asset` | L2 runtime module | Manifest, packages, loading, lifetime and memory budget |
| `asset_tools` | Development module | Asset files, import and the local index |
| `cooking` | Development module | Processors, dependency graph and package building |
| `ddc` | Development module | Derived data cache |

`asset` depends on `core`, `di`, `platform`, `debug_ui`, `io`, `jobs`, `compression`, `schema` and `serialization`. It knows no concrete asset type. Modules such as `render` own their types and provide a [loader](#loaders) and a [processor](#processors) for each.

| Term | Meaning |
| --- | --- |
| Source file | Original file from another program, such as `brick.png` |
| Asset file | Editable YAML file with an ID, such as `brick.wgtexture` |
| Cooked asset | Result for the runtime, made of a description and optional parts |
| Level | Part that adds detail to a streamed asset, such as a large mip or a fine LOD |
| Runtime object | Handwritten object such as `render::Texture` |

## Files

| Group | Extensions |
| --- | --- |
| Graphics | `.wgtexture`, `.wgmesh`, `.wgmaterial`, `.wgmatinst` |
| Effects | `.wgvfx`, `.wgscreenfx`, `.wgdecal`, `.wgflare` |
| [World](world.md#scope-and-dependencies) | `.wgscene`, `.wgregion`, `.wgprefab` |
| [Localization](localization.md) and [fonts](text.md) | `.wgloc`, `.wgfont` |
| [Game UI](ui.md) | `.wgui`, `.wguistyle`, `.wguishader` |
| [Physics](physics.md#shapes-and-surfaces) | `.wgshape`, `.wgsurface`, `.wgphysskeleton` |
| [Animation](animation.md#assets) | `.wgskeleton`, `.wganim`, `.wganimgraph`, `.wganimpair` |
| [Audio](audio.md#files) | `.wgsound`, `.wgbank`, `.wgvoice`, `.wgmusic` |
| [Scripts](scripting.md) | `.wgscript`, and `.wgdata` for script data |
| Project | `.wgame`, `.wgroots`, `.wgplugin` |
| Delivery | `.wgpak` for packages, `.wgmanifest` for the manifest |
| Cache | `.wgcooked` for one cooked asset, also used for the [cooked project](app.md#project) |
| [Saves](save.md#file-format) | `.wgsave`, not an asset |
| Reserved | `.wgmod` for user packages |

Source files keep their own format. [Plugins](#extensions) may add asset types with their own `wg` extension.

### Folder layout

**All projects use the same folders below `assets/`**, so everyone finds files without asking. The engine and plugins use those that they need.

| Folder | Contents |
| --- | --- |
| `scenes/` | [One folder for each scene](world.md#scene-folder) with its regions and other parts |
| `prefabs/` | Prefabs |
| `meshes/`, `textures/`, `materials/` | Meshes, textures, materials and their instances |
| `effects/` | VFX, screen effects, decals and lens flares |
| `animations/`, `physics/`, `audio/` | All assets of these systems, including skeletons and voices |
| `scripts/` | Scripts and script data |
| `ui/`, `fonts/`, `locale/` | Game UI with its own textures, fonts, translations for each language |
| `game.wgroots` | [Roots](#packages) of the packages |

- **Required, checked by tools:** all scenes are below `scenes/`, and nothing else is there. Cooking fails otherwise.
- **Recommended:** all other folders. Tools do not check them, because references use IDs and files can move at any time.
- Group larger folders by theme, such as `meshes/props/` or `textures/walls/`. Use the same themes everywhere.

### Asset files

**One file holds everything about an asset.** There are no separate metadata files.

```yaml
# assets/textures/walls/brick.wgtexture
type: wmoge.render.Texture
id: 0f6d2b0a-3f5e-4a0c-8a58-6f0f7a5f9d21
version: 1
import:
  importer: wmoge.texture
  source: sources/walls/brick.png
  settings:
    use: Color
```

| Section | Contents |
| --- | --- |
| Header | Type, ID and version |
| `import` | Importer, source, selected part of the source and settings. Everything needed to import again |
| `data` | Fields edited in the engine, in the [editable schema form](schema.md#editable-files) |

- Imported assets such as textures usually have only `import`. The processor computes their description, for example size and format. Materials and scenes usually have only `data`.
- Import settings are ordinary schema structs. The importer determines their type.
- Paths are relative to the content root of the project, engine or plugin.
- **Scripts are plain text instead of YAML.** Their first statement holds kind, name, ID and metadata, and the [script compiler](scripting.md#language) reads them.
- The ID never changes, even when the file is moved or renamed. References use only the ID.

### Engine content

`engine/assets/` holds content that several games need or that the engine uses as a default, such as the screen effects `damage` and `distortion`. Test and demo content belongs to samples.

- The tools add it as the content root `engine` without a parameter. The build and the SDK place a copy beside the tools, with its sources, because cooking needs both.
- Games refer to these assets by ID like to their own. Only used ones end up in a package. A roots file names them with a complete path, such as `engine:/assets/effects/damage.wgscreenfx`.
- A game never edits them. To change one, it makes a copy, which gets a new ID.

## Import and editing

**Import** reads and validates a source file, then creates asset files with new IDs. A file with several objects, such as an FBX, creates one asset file per object, and each names its part.

Import converts nothing. Cooking reads the source again, so a changed source needs no separate step. Import again only if the structure changed. This adds new parts, reports missing ones and keeps existing IDs and settings.

**Editing** follows four steps.

1. A change affects only the document in memory. The editor clearly shows it as unsaved.
2. Saving writes the asset file through [durable replacement](io.md#safe-writes).
3. The save triggers cooking directly. A file watcher does the same for changes from outside, such as version control or an image editor.
4. The new version [replaces the old one](#reloading) in the running editor.

If cooking fails, show the error and keep the old version.

**Index.** Tools scan the asset files and keep a local index of ID, type, path and references under `.wmoge/`. It can be deleted and rebuilt at any time. Two files with the same ID, usually after copying a file, are an error. Offer to give one a new ID.

Report every file under `assets/` with an unknown `wg` extension, because the plugin that owns it may be missing. [Roots files](#packages) are the only exception.

## Cooking

### Processors

Each asset type has one processor in a development module. It reads the asset file and sources, then returns the description and parts.

- A processor has a version. Raise it when its output changes.
- It declares every input before it runs: source files, additional files and other assets whose content affects the result. It may read nothing else.
- Processing runs in background tasks and is deterministic. Results baked on the GPU may differ slightly between machines. Their key covers only the inputs.
- Types without a processor use their fields as the description. This suits types without parts.
- A type whose `data` is more than the fields of one object, such as a scene, registers an `AssetFormat`. It reads the section, lists references and adds all values to the key.
- Single components of a scene can have their own [editable form](world.md#compiled-data).
- A processor can also declare the editable contents of other assets as inputs. Scenes use this for prefabs.
- Every read goes through the context, which rejects undeclared files and files that changed after their hash was taken.
- Another asset is available as cooked data. It is cooked first, and assets that need each other's contents are an error.
- [Reflection](schema.md#collecting-references) collects references from the description. The script system reports those of scripts and script data.

### Extensions

The [development parts of plugins](plugin.md#development-parts) add asset types, importers, processors and components. The asset tool, the editor and the launcher in Development load them in the same way.

| Registry | Module | Contents |
| --- | --- | --- |
| `AssetRegistry` | `cooking` | Asset types with their extension and [placement](world.md#scene-folder), importers and processors |
| `ComponentRegistry` | `scene_tools` | Editable form of components for [scenes](world.md) |

They are separate, so a texture importer does not depend on scenes.

- The program creates both, adds the types of the engine and offers them to the plugins in [`register_types`](plugin.md#registration-context). They do not change afterwards.
- `AssetRegistry` creates and owns the importers and processors. They create expensive objects, such as a compiler, on first use.
- **Importers and processors get no settings or services.** A result that depends on something undeclared would come from the cache although it is outdated. [Baking](render-lod.md#baking-requirements) is the exception. The context of a processor offers a GPU device without a window. The tool creates it on first use, so a run that finds all results in the cache needs no GPU. Without one, a missing result is an error. All GPU work runs on one thread of its own.
- Two plugins with the same type, extension, importer name, component or processor for one type are an error that names both. The program does not start.

In shared builds, the tool and all plugins use the development modules of one [library](build-system.md#03-static-and-shared-linkage). In static builds, plugins are linked, so a game builds its own asset tool with [`wmoge_add_asset_tool()`](build-system.md#06-plugins-and-executables).

### Derived assets

Cooking an asset can produce further assets, such as the [HLOD](render-lod.md#hlod) and [light probes](render-gi.md#baking) of a scene or the [impostors](render-lod.md#impostors) of a mesh.

- They have no asset file. Their **synthetic ID** is computed from the ID of the owner, the kind and a stable key such as level and area.
- They belong to their owner, are cooked and removed with it and do not appear in the editor as separate files. Authors cannot reference them.
- The processor of the owner declares them with their own inputs and parameters. They see nothing else of the owner, so each has its own cache entry and a small change rebuilds only a part.
- In the manifest, packages and runtime they are ordinary assets.

### Derived data cache

The DDC stores finished results under `.wmoge/`, one `.wgcooked` file per asset. The key is a 128-bit fingerprint of everything that affects the result.

| Included in the key |
| --- |
| Type, ID, all values of the asset file including defaults, import settings |
| Contents of all declared files, keys of all declared assets |
| Processor version, [layout hash](schema.md#tables-and-registration), LZ4 version and level |
| Target platform |

If the key exists, use the stored result. Otherwise cook and store it with a [rebuildable write](io.md#safe-writes). Remember size and modification time of inputs, so unchanged files need no new hash. Comments and formatting of an asset file do not matter. Damaged entries are cooked again. Packaging checks all blocks of the entries it uses, other runs only their tables, because that would read the whole cache. A cache shared by a team can come later.

### Dependency graph

**The asset graph is built automatically from references.** Nobody maintains lists by hand. Store the direct dependencies of each asset in the manifest.

| Reference | Packaged | Loaded with its owner |
| --- | --- | --- |
| Ordinary | Yes | Yes |
| `[on_demand]` | Yes | No, only when requested |
| `editor_only` | No | No |

Use `[on_demand]` where loading everything at once is wrong, such as the [regions](world.md#loading-regions) of a scene or a door that leads to the next scene. Reject cycles of ordinary references with the full chain. Cycles through `[on_demand]` are allowed.

### Packages

**Roots** determine what a game contains. A roots file lists the [folders of scenes](world.md#scene-folder) and other assets that nothing references.

```yaml
# assets/game.wgroots
scenes:
  - ui/main_menu
  - ui/loading_screen
  - hospital
assets:
  - { name: ui/cursor, path: ui/cursor.wgtexture }
```

Cook the roots and everything they reference. Unused assets stay out. An optional `name` lets code find an asset without a reference. Paths of scenes are relative to `assets/scenes/` and also their names, such as `ui/main_menu`. Names are unique.

Cooking a package fails if an asset is missing, invalid or has unknown fields. Report all problems together.

Cook [language packages](localization.md#language-packages) as separate roots per locale. Shared data goes in the base package. A locale-specific reference must not force a different language pack to load. Resolve language variants through manifest entries rather than eager dependencies from every widget.

## Cooked data

| Piece | Example | Lifetime |
| --- | --- | --- |
| Description | [Cooked block](schema.md#cooked-blocks) of `TextureDesc` | While the asset is loaded |
| Base part | Smallest mips, coarsest LOD | Until the loader has used it |
| Levels | One large mip, one finer LOD | Until the loader has used them |
| [Sequential part](#sequential-parts) | Rest of a long sound | Read in small pieces while playing |

**Large assets are never loaded in one go**, neither in the game nor in the editor. Each part is a range of bytes that can be read on its own. The base part is small and makes the asset usable. Levels add detail and are [streamed](#streaming), ordered from coarse to fine. Processors choose the split. Small assets have only a base part, and materials and scenes need no parts at all.

The description is always the first piece, followed by the base part and the levels. The blocks of one piece follow each other in one package, so one read fetches it. Description and base part share a package.

**Manifest.** One [cooked file](serialization.md#cooked-files) describes all packages. It stays in memory while the game runs.

| Table | Contents |
| --- | --- |
| Packages | File name, size, build fingerprint and optional language tag |
| Language variants | Logical table, font family or [voice table](audio.md#dialogue) and language tag mapped to asset ID |
| Assets | ID, type, description, parts and dependencies, sorted by ID |
| Dependencies | Asset index and whether it loads on demand |
| Pieces | Package and block range of each description and part, including sequential parts |
| Blocks | Offset, stored and original size, codec and checksum |
| Names | Hash of the public name and asset index |

**Package files** contain a short header and compressed blocks. The header holds the build fingerprint, which must match the manifest. Every piece consists of independent [LZ4 blocks](compression.md#using-blocks) of up to 256 KiB. Build a package under a temporary name and rename it when complete. The fingerprint is a hash of the manifest, which contains all checksums. Equal content therefore gives equal files.

The asset system checks indices, order and sizes of the manifest once at startup and rejects cycles of ordinary references.

## Runtime

```cpp
asset::AssetGroup group(asset_system);
group.add(door.target);          // AssetRef<Scene>
group.add("ui/cursor"_sid);      // Public name
WG_TRY(group.request());

// In later frames
if (group.get_state() == asset::AssetState::Ready) {
    const Texture& cursor = textures.get(cursor_handle);
}
```

`request` returns the first failure of `add`, so callers check only once.

### Records and handles

`AssetSystem` keeps one record per manifest entry with state, retain count and handle. **There is no base class for assets.** Each type has its own pool.

| State | Meaning |
| --- | --- |
| `Unloaded` | Not in memory |
| `Loading` | Requested, not usable |
| `Ready` | The asset and all its ordinary dependencies can be used, at least with their base parts |
| `Failed` | Loading the asset or a dependency failed |

**An asset must not be used before it is ready.** There are no replacement objects in the game.

- A handle exists from the request on, but only identifies the asset. Its slot holds an empty object until loading finishes. Accessing it earlier is a programming error, checked in Debug and Development.
- Data that references an asset keeps its slot, even for `[on_demand]` references. The handle therefore stays the same when the asset is loaded, unloaded or [reloaded](#reloading).
- Assets without their own runtime class use a pool of `asset`. Register them with `add_data` and read the description with `AssetSystem::get_data`.
- The generated [`AssetTraits`](schema.md#assets) link a runtime class to its schema, so typed handles lead back to their assets.

### Loading

| Step | Where | Work |
| --- | --- | --- |
| 1. Request | Main thread | Follow the manifest graph, reserve slots and handles for all missing assets |
| 2. Read | IO threads | Read descriptions and base parts through [`AsyncIo`](io.md#asynchronous-requests), dependencies in parallel |
| 3. Prepare | Background tasks | Check and decompress blocks, validate the description, fill in handles, call the loader's `prepare` |
| 4. Finish | Main thread | Call the loader's `finish`, which creates objects and waits for uploads |
| 5. Publish | Main thread | Mark assets as ready, dependencies first |

`AssetSystem::update()` runs steps 4 and 5 once per frame in the [streaming stage](../architecture.md#runtime-pipeline), within a time budget. Request and release only from the main thread. Nothing blocks a frame.

- An asset already loading or loaded is shared.
- Requests have the [IO priorities](io.md#scheduling) `High`, `Normal` and `Low`.
- A fixed budget limits the memory of reads and decompressed parts. Further requests wait. A part that can never fit fails with `OutOfCapacity`.
- Initialization reserves all storage except descriptions. Background tasks allocate them once per load.
- Releasing a group while it loads cancels its queued work. Memory is reused only after running operations end.

### Streaming

An asset becomes ready with its description and base part. Finer levels follow only when something needs them.

| Concern | Owner |
| --- | --- |
| Choosing the wanted level, for example from size on screen | Module that owns the type, such as [`render`](render-lod.md#streaming) |
| Reading, decompression, order, budget | `asset` |
| Creating and replacing GPU resources | Loader |

- `AssetSystem::set_wanted_level(asset, level, priority)` states a wish and returns immediately. The latest wish counts. The asset keeps working with the levels it has.
- Levels load in order from coarse to fine, so the loaded ones never have gaps. They pass through the same steps as other loads.
- Changing levels happens at the publish step and keeps the handle.
- Lowering the wish makes finer levels removable. They stay until memory is needed.
- If a level fails to load, log an error and keep the current ones. The asset stays ready.

The game and the editor use the same path. Only operations that need full detail, such as a texture preview, ask for the finest level.

### Sequential parts

Long [sounds](audio.md#streaming) and later videos are read from start to end, and used data is dropped. Levels do not fit, because they stay and build on each other.

- An asset can have one sequential part. The asset is ready with its base part, which contains the start.
- The asset system never loads the sequential part itself. `find_sequential_part(asset)` returns its file and block ranges, on the main thread.
- The owner reads blocks through [`io`](io.md#scheduling) from its own thread, in any order, and owns the buffers. It must keep the asset loaded meanwhile.
- Data that is already compressed, such as Opus, is stored with the [codec](compression.md) `None`.

### Loaders

A loader connects one asset type to the system. The owning module registers it in the `LoaderRegistry` during [service initialization](di.md#registration).

```cpp
class AssetLoader {
public:
    virtual RawHandle        reserve(AssetIndex asset)          = 0; // Main thread
    virtual Status           prepare(const LoadContext& load)   = 0; // Background task
    virtual Result<LoadStep> finish(const LoadContext& load)    = 0; // Main thread
    virtual u64              get_memory_size(RawHandle handle)  = 0; // Main thread
    virtual void             trim(RawHandle handle, u32 level)  = 0; // Main thread
    virtual void             unload(RawHandle handle)           = 0; // Main thread
    virtual void             free_slot(RawHandle handle)        = 0; // Main thread
};
```

- `LoadContext` provides handle, description, the part to load, its level and scratch memory. `prepare` and `finish` run once for the base part and again for each level. In `finish`, it also provides the asset system, so a loader can look up handles of other assets.
- `get_memory_size` returns the CPU and GPU bytes of the object. The system adds the description itself.
- `trim` removes all levels finer than the given one, including one that was only prepared. Types without levels do nothing.
- `finish` returns `Pending` while a GPU upload runs and is called again in the next frame. Textures copy their parts into staging memory of the [`Uploader`](rhi.md#uploads). If it is full, return `Pending` and try again.
- The system frees the part after `finish` returns `Done`. The description stays until `unload`.
- After `prepare` has run, `unload` follows even if loading was canceled or failed. A canceled or failed level is removed with `trim` instead.
- `unload` must follow the rules for resources still in use by the GPU.

### Lifetime and memory

- **`AssetGroup` retains its assets** and releases them together. Use one per scene, [region](world.md#scenes-and-regions) or menu. Each [roaming object](world.md#roaming-objects) also keeps its prefab loaded.
- A retained asset also retains its ordinary dependencies.
- Copying a handle or `AssetRef` retains nothing.
- **A released asset is unloaded at the earliest two updates later**, because rendering [still draws the previous frame](runtime.md#shared-data).
- Released assets stay cached. When the memory budget is exceeded, first unload those released longest ago, then remove levels finer than wanted. If that is not enough, refuse finer levels until memory is free. `unload_unused` removes all released assets at once.
- A loader can have memory of its own, such as the geometry buffer. If it reports `OutOfCapacity`, unneeded data of the same loader is removed in the same order and the load continues. A level that still does not fit waits until something else is released.
- Base parts of retained assets are never removed.
- The budget counts CPU and GPU memory as reported by the loaders. If the base parts of retained assets alone exceed it, log a warning and continue until an allocator or the RHI refuses.

### Failures

If an asset fails, every asset that needs it fails too. The group reports `Failed` and the first cause. `AssetSystem::format_failure` writes the whole chain of assets. The game decides what to do, such as returning to the menu. Nothing is retried automatically. The failure is forgotten once nothing retains the asset.

| Problem | Result |
| --- | --- |
| Unknown ID or name | `NotFound` |
| Manifest and package do not match, unknown type or old layout | `VersionMismatch` |
| Wrong checksum or damaged data | `CorruptData` |
| Read error | Status of `io` |

## Development source

`AssetSource` finds and reads cooked pieces. The rest of the system does not know where they come from.

| Source | Used by | Data |
| --- | --- | --- |
| Packages | Shipping, packaged Development builds | Manifest and `.wgpak` |
| DDC | Editor, launcher in Development | `.wgcooked`, cooked first if needed |

A source returns its manifest and either an open file or a path for each mounted package. Keep mounted packages open. Leave unselected language packs closed until needed for selection or fallback. Retire a previous pack after outstanding loads and users finish. Open DDC paths per load because the cache may exceed the process file limit.

A `.wgcooked` file starts with a checked table of its pieces, blocks and dependencies, followed by the same compressed blocks as in a package. The DDC source therefore also reads single levels, and packaging copies the blocks. The DDC source belongs to the development modules. When the launcher starts a project, it cooks the roots and their dependencies before the game begins. The editor cooks what it opens and what changes.

**Missing assets are tolerated only in the editor.** Its source supplies a visible replacement for the type, such as a checkerboard texture, and marks the asset as missing. If a type has none, the asset fails. The document keeps the original ID, so saving never loses a reference.

### Reloading

1. Cook the changed asset and every asset that uses its content as an input.
2. Load the description and base part of the new version beside the old one. Levels stream again afterwards.
3. Replace the object behind the same handle between two frames, then unload the old one.

Users of an asset resolve its handle each time and keep no pointers across frames. A new version may have new dependencies, which load first. Reloading exists only in Debug and Development.

## User packages

[User packages](../architecture.md#user-packages) come later. A `.wgmod` file will contain its own manifest and data. The format allows several manifests. Checking untrusted values, name conflicts and replacing game assets need their own design.

## Delivery

Implement in this order as part of M06.

1. Cooked data, manifest, packages, loading, streaming and lifetime with a simple test type.
2. Asset files, import, processors, DDC and the development source.
3. [Extensions](#extensions): the development library, `AssetRegistry`, plugins in the asset tool and the static asset tool of a game. Verify with a test plugin that has its own asset type, importer and component, in shared and static builds.
4. Texture, mesh and material types together with `render`.
5. Reloading and editor replacements with the editor in M09.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Everything in the asset file | Half as many files, and nothing can be separated. Source files alone carry no ID | Sidecar files can describe any file but get lost when files move |
| Import converts nothing | One conversion path, and changed sources are picked up automatically. Cooking needs the source files | Storing imported data avoids sources but adds large files to version control |
| Large assets always stream | Assets are ready quickly and memory follows what is visible. Detail appears later, and each large type needs a way to replace levels | Loading everything is simpler but wastes memory and delays every scene |
| No replacements in the game | Ready means usable, so code has no special cases. Loading takes until the base part of the last dependency arrives | Default objects hide missing data and need one version per type |
| Handles before loading | Descriptions can be completed in the background, and reloading keeps identity. Early access must be checked | Handles after loading force dependencies to load one after another |
| Dependencies in the manifest | The whole graph is known at once and loads in parallel | Dependencies only in blocks need one read per level of the graph |
| Records and typed pools | No virtual calls or casts in frequent use. General code works with IDs | A base class is convenient for tools but adds indirection to every access |
| Groups for lifetime | Matches scenes and regions and avoids one counter change per reference | Counted references are automatic but cost work on every copy and hide who keeps an asset |
| Two registries for extensions | Plugins depend only on what they extend, and one object serves everything about assets | One registry for all would tie every importer to scenes. Four separate ones make plugins ask for each |
| Derived assets with synthetic IDs | Baked data uses normal loading and streaming and stays with its owner | Extra parts of the owner need their own loading path. Real asset files get outdated and clutter projects |
| Roots decide the contents | Unused assets never ship. A forgotten root is noticed as a missing name | Packaging everything is simple but ships test content |
| One layout for all projects | Files are easy to find, and examples, samples and tools agree. An object is spread over several folders | Folders by object keep a prop together, but shared textures and materials have no clear place |
| Only `scenes/` is checked | Protects what belongs together and leaves room for special cases. Other folders can drift apart | Checking every type forces files to move for small experiments |
| `wg` prefix for all files | Clear ownership, no clash with other programs | Short names such as `.mesh` and `.scene` are used by other engines |

## References

- [LZ4 block format](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)
