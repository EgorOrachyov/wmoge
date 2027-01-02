# Schema

[Architecture](../architecture.md#schemas-and-generated-data) · [Core](core.md) · [Math](math.md) · [Build system](build-system.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

A schema describes data that is saved, edited or cooked, such as materials, scenes, settings and components. A tool turns `.wgschema` files into C++ types and tables. Everything that reads, writes, edits or loads this data works from the same description.

| Part | Location | Depends on | Responsibility |
| --- | --- | --- | --- |
| `schema` | L2 runtime module | `core`, `di`, `math` | Type registry, loading tables, cooked blocks and references |
| `schema_tools` | Development module | `core` | Parser, checks and C++ generation |
| `reflection` | Development module | `schema`, `schema_tools` | Full type descriptions and general access to objects for editors and tools |
| `serialization_tools` | Development module | `reflection` | Read and write YAML and JSON, write cooked blocks |
| `wmoge_schema_compiler` | Command-line tool | `schema_tools` | Generate files for a module |

| Concern | Owner |
| --- | --- |
| Loading blocks from files and packages | [`serialization`](serialization.md), `asset` |
| Settings values, files and layers | [`config`](config.md) |
| Asset files, identity, loading and handles | [`asset`](asset.md) |
| Component storage and entities | [`ecs`](ecs.md), `world` |
| GPU structs and shader bindings | [Shader declarations](shaders.md#generated-code) |

Exclude inheritance, generic types, unions, maps and executable code. An [`api`](#script-apis) only declares functions. Script data types belong to the [scripting system](../architecture.md#product-structure), which stores them as bytes inside its own assets.

**A new schema always needs generated and compiled C++.** Only the engine, plugins and native game modules contain schemas. Game projects without native code and [user packages](../architecture.md#user-packages) use the existing types.

## Language

```text
namespace wmoge.render;

import "render/texture.wgschema";

enum BlendMode : u8 { Opaque, Cutout, Transparent }

/// Overrides the parameters of a material.
asset MaterialInstance {
    parent:    ref<Material> [required];
    blend:     BlendMode = Opaque;
    /// Zero is a mirror, one is fully rough.
    roughness: f32 = 0.5 [range(0, 1), category("Surface")];
    textures:  array<TextureSlot>;
    comment:   string [editor_only, multiline];
}

struct TextureSlot {
    name:    string_id;
    texture: ref<Texture>;
}
```

This example shows the language. The [render design](render-materials.md) defines the real type.

| Declaration | Meaning |
| --- | --- |
| `enum Name : u8 { ... }` | Named values, numbered from zero unless given |
| `flags Name : u32 { ... }` | Named bits that can be combined |
| `struct` | Plain group of fields. [Settings](#settings) are structs with a section name |
| `component` | Struct for [ECS storage](#components) |
| `asset` | Stored description of an [asset](#assets), the root of its own file. Only assets can be the target of `ref` |
| `model` | Values that C++ shows in the [game UI](#ui-models) |
| `api` | Functions, events and component fields for [scripts](#script-apis) |

| Field type | Notes |
| --- | --- |
| `bool`, `i8` to `i64`, `u8` to `u64`, `f32`, `f64` | Fixed width |
| Math types such as `Vec3`, `Quat`, `Transform`, `Color` | Mapped to [Math](math.md) |
| `string`, `string_id` | UTF-8 text, or a name of which cooking keeps only the hash |
| `string<64>` | Text with a fixed maximum size in bytes, stored in a `FixedString`. Only in [settings](#settings) and [models](#ui-models) for now |
| `array<T>`, `array<T, 4>` | Growable or fixed length. A file can leave out the last elements of a fixed one, which then have their default |
| `optional<T>` | Value that may be absent |
| `ref<Asset>`, `entity` | Reference to an asset, or to an entity in the same scene, region or prefab file, written as its node ID |
| `object` | Reference to a [persistent object](world.md#persistent-objects) in any file of the scene, stored as its `ObjectId` |
| `uuid` | Any other permanent ID, stored as a `Uuid` and written as text. Creates no reference |
| Enums, flags and structs | By name. Imported ones may need their namespace |

- A field has a name, a type, an optional default and optional attributes. Without a default, the value is zero, empty or absent.
- The default of `Vec2`, `Vec3`, `Vec4` and `Color` is a list of numbers, such as `color: Color = [1, 1, 1]`. Alpha can be left out and is then 1. `range`, `min` and `max` apply to it as well.
- **Give a field a default if zero makes no sense**, such as the color of a light or the size of a volume. Use `optional` only if absence has its own meaning.
- Write a map as an array of structs with a key and a value.
- A struct cannot contain itself, directly or through an array. Use indices for trees and graphs.
- An array cannot contain another array directly. Put the inner one in a struct.
- `//` starts a comment. `///` documents the next item and becomes the C++ comment and editor tooltip.

### Imports

A file states every schema file it uses. Quotes mean a file of the same module, relative to the importing file. Angle brackets mean a file of another module or plugin, starting with the module name.

```text
namespace game.encounters;

import "wave.wgschema";
import <world/scene_data.wgschema>;

component Spawner {
    prefab: ref<wmoge.world.Prefab>;
    wave:   Wave;
}
```

- **Schemas follow the dependencies of the C++ modules.** A module imports only from its [public dependencies](build-system.md#02-modules-and-validation) in CMake, because its generated headers are public. Plugins import from the engine modules they list and from public plugin dependencies. The [layer rules](../architecture.md#runtime-layers) therefore apply without a second set of rules. The engine never imports from plugins.
- Imports form a graph without cycles, both between files and between modules.
- Imports are not passed on. A file that uses a type imports the file that defines it.
- Types of other modules can be used wherever own types can. Each type is generated and registered only by the module that owns it.

### Attributes

The list is fixed. An unknown attribute, or one that does not fit the field type, is an error.

| Group | Attributes |
| --- | --- |
| Validation | `range(min, max)`, `min`, `max`, `max_length`, `required` |
| Editor | `name`, `category`, `unit`, `step`, `hidden`, `multiline` |
| Data | `editor_only`, `on_demand`, `was("OldName")` |
| Settings | `settings("section")` on a struct, `user` and `live` on a field |
| Saves | `save` on a field of a component or struct, kept in [save games](save.md#marking-fields) |

Editors show `name` as the caption of a field and `unit` behind its value, such as `[name("Brightness"), unit("lm")]`. `unit` fits numbers, vectors and colors. **Fields with a physical meaning always state their unit.**

Validation runs when files are read, edited and cooked. `editor_only` removes a field from cooked data and runtime types. `save` does not fit `entity` fields. `on_demand` marks a reference whose asset is packaged but [not loaded automatically](asset.md#dependency-graph).

### Settings

A struct with the `settings` attribute holds typed settings. Its fields are limited to `bool`, numbers, enums and `string<N>`. `user` marks options that players may change, `live` fields that take effect [while running](config.md#live-settings). `live` does not fit strings, and numbers need a `range` with it. [Configuration](config.md#defining-settings) defines the text form, files and layers.

## Identity and changes

**A type is identified by its full name**, such as `wmoge.render.MaterialInstance`. Data stores the `StringId` of this name. Reject names whose hashes collide. The tool can derive a deterministic UUID from the name for systems that need one. Nobody writes UUIDs in schemas.

| Change | Editable files | Cooked data |
| --- | --- | --- |
| Add a field | Old files get the default | Cook again |
| Remove a field | Reported as unknown | Cook again |
| Rename a field or type | Found through `was` | Cook again |
| Change a field type | Error if the value does not fit | Cook again |

- Editable files load **by field name**. An unknown field is one that a file contains but the schema does not, usually after a field was removed or misspelled. Report it with its file and line. Loading continues, but cooking fails until the file is corrected. The editor asks before saving a file without it.
- Cooked data carries a layout hash and is **never migrated**.
- The tool compares a schema with its last generated output and warns when a name disappears without `was`.
- Defer migration functions. Editable files already record a version number, so migrations can be added later.

## Generated types

Every schema type has up to two C++ forms.

| Form | Example | Used by | Strings and arrays |
| --- | --- | --- | --- |
| Cooked | `render::TextureSlot` | Runtime | Offsets into one memory block. Read-only |
| Editable | `render::TextureSlotSource` | Tools and editor | `std::string`, `std::vector` |

An `asset` adds the suffix `Desc` to its cooked form, such as `render::MaterialInstanceDesc`. The plain name belongs to the [runtime object](#assets).

**Types with only fixed-size fields and no `editor_only` field have one struct for both forms.** References and `string_id` are the exceptions, because they differ between the forms. The editable form of a `string_id` is its text in a `std::string`, so files can be written again.

```cpp
class Material;

struct MaterialInstanceDesc {
    schema::AssetRef<Material>       parent;
    schema::CookedArray<TextureSlot> textures;
    f32                              roughness = 0.5f;
    BlendMode                        blend     = BlendMode::Opaque;
};
```

- Generated types are plain structs without base classes, virtual functions or constructors.
- Order the fields of cooked types by falling alignment to avoid gaps, keeping the schema order otherwise. Write remaining padding as zero, so equal input gives equal bytes.
- Generate compile-time checks for size, offsets and trivial copying.
- Format the output like handwritten code. Tables use designated initializers without default values and show type names instead of hashes.
- Commit generated files under the owning module's [`generated/`](build-system.md#07-generated-code-and-retail-isolation) directory. Each schema produces its own runtime header, editable header and loading table source. Preserve the path below `schemas/` and translate imports into includes. Editable types and full descriptions belong to development targets. See [schema generation](../development.md#schema-generation).

### Types of other modules

What the generated code needs depends on how a type is used.

| Use | Generated code | Reason |
| --- | --- | --- |
| `ref<Prefab>` | Forward declaration of `class Prefab`, no include | Both forms hold only an ID or a handle and use the class as a tag |
| Struct, enum or flags as a value | Include of the header of the other module | The value is stored inline, so its size and layout must be known |

- **References own nothing**, so no form needs a pointer to the asset. `AssetRefSource<Prefab>` is a UUID, and `AssetRef<Prefab>` becomes a `Handle<Prefab>`. Only code that uses the asset, such as a system that spawns it, includes the header of the runtime class.
- Editable structs also hold their values directly. A `std::unique_ptr` would avoid the include but make copying, comparing and describing them more complex.
- **Loading tables are complete within their module.** For an imported struct, the generator writes a private copy of its field table. Windows cannot link constant tables across DLLs. Compile-time checks compare size and offsets with the real type, so outdated generated code does not compile.
- Generated functions of a plugin use its [own export macro](build-system.md#03-static-and-shared-linkage), so other plugins can import its schemas in shared builds.

### Assets

**A schema describes what is stored, not the runtime object.** For `asset Texture`, three C++ types exist.

| Type | Origin | Purpose |
| --- | --- | --- |
| `TextureDesc` | Generated | Stored description, such as size, format and mip count |
| `TextureSource` | Generated | Editable form for tools |
| `class Texture` | Handwritten | Runtime object with its description and RHI handles |

- The generator only forward-declares `class Texture`. `ref<Texture>` becomes the typed [`AssetRef<Texture>`](#references), whose handle leads to the runtime object.
- Assets without own runtime behavior, such as a starting inventory, need no handwritten class. Their handle leads to the description.
- `schema::AssetTraits<Texture>` names the description and the type ID, so generic code can start from the runtime class.
- The type name in files stays `wmoge.render.Texture`, without a suffix.
- Large data such as pixels and vertices is not part of the schema. Packages store it as separate bytes, which can be dropped after the upload to the GPU.

**Runtime assets have no common base class.** The asset system keeps one record per asset with ID, type, state and retain count. Each type has its own pool and one loader that creates and removes its objects. The [asset design](asset.md#runtime) defines records, loaders and lifetime.

## Tables and registration

| Table | Contents | Builds |
| --- | --- | --- |
| Loading table | Type name hash, size, alignment, layout hash, and the position of every string, array and reference | All |
| Settings table | Section, field names, types, offsets, limits, enum names and the marks `user` and `live`. Only for settings structs | All |
| [Save table](save.md#marking-fields) | Name hashes, old names, types and offsets of fields with `save`. Only for types that have any | All |
| Description | Names, field types with their elements, offsets, defaults, attributes, documentation and operations for objects, growable arrays and optional values | Debug and Development |

Tables are constant data. Each module has one generated function in `registration.generated.cpp` that registers all its schema tables with the `TypeRegistry` during startup. If any table fails, the registry rolls back the entire module. Plugins do this in a [separate step](plugin.md#startup) before settings are read. Nothing registers itself through static constructors. The registry checks for duplicates and is then frozen.

**Generic code uses the description instead of generated code per type.** One property panel can show every type, and one reader handles every file. If a type ever becomes too slow, the generator can produce special code for it.

The layout hash covers field names, types, offsets, enum values and all nested types. Defaults, attributes and comments do not affect it.

## Editable files

YAML is the main format. JSON files use the same reader. Tools write JSON where another program needs it. Defer an editable binary format.

```yaml
type: wmoge.render.MaterialInstance
id: 7c9e1f52-2b7d-4c3a-b0c4-9e5d1a6f3b20
version: 1
data:
  parent: 5b1c0c1e-7a0e-4a52-9a35-0d7c3e2f8a11
  blend: Cutout
  roughness: 0.7
  textures:
    - { name: albedo, texture: 0f6d2b0a-3f5e-4a0c-8a58-6f0f7a5f9d21 }
```

- Asset files also contain an `id`, and imported assets an `import` section. The [asset design](asset.md#asset-files) defines both. Plain structs need neither.
- Write enums by name, flags as a list of names, and asset and entity references as UUIDs.
- Write math types as a list of their numbers in storage order, and a `Transform` as `translation`, `rotation` and `scale`.
- `null` is an absent optional value or an empty reference.
- Reject numbers that are not finite and text that is not UTF-8.
- **Write only fields that differ from their default**, in schema order. Files stay short and show what the author changed. A missing field always means the current default, so changing a default in the schema also changes every file that relies on it.
- Compare arrays as a whole. If one differs from its default, write all its elements. Each element again omits its own defaults.
- Report errors with file, line and field path. Continue after an error to report several at once. An invalid field keeps its default.

`serialization_tools` reads, writes and cooks any editable object through its description.

```cpp
serialization_tools::Diagnostics diagnostics;
serialization_tools::Document    document;
render::MaterialInstanceSource   material;
const reflection::ObjectView     object(material);
if (document.parse(path, text, diagnostics) && document.read(object, diagnostics)) {
    ok = serialization_tools::cook_object(object, {}, block, diagnostics);
}
```

`cook_object` also fails if the diagnostics already contain a problem of the file, such as an unknown field.

## Cooked blocks

A cooked value is one continuous memory block.

| Part | Contents |
| --- | --- |
| Header | Type name hash, layout hash, size and alignment |
| Asset list | UUID and type of every referenced asset, each once |
| Data | The root struct, followed by its strings and arrays |

- A block contains every field, including those equal to their default.
- Strings and arrays store a count and a 32-bit offset relative to their own position. A block can be moved in memory and is at most 2 GiB.
- Blocks are little-endian and identical on all supported platforms.
- Compression and checksums belong to the container that stores the block.

The [runtime representation](../../engine/runtime/schema/include/wmoge/schema/schema.hpp) starts on an eight-byte boundary. The 32-byte header records the total byte size and root alignment. Each asset record takes 24 bytes. The root immediately follows the records. Append array and string payloads in depth-first cooked field order, reserving each array's entire inline element range before its children. Align payloads to their element type and use zero offsets for empty ranges. This order lets the loader reject overlapping payloads without scratch storage. Optional values store a presence byte after their inline value.

**Loading.** Check the header, then follow the loading table to verify that every string, array and reference lies inside the block and is aligned. After this single pass, the runtime reads the data directly without parsing or further allocation. Values in the packages of a game are trusted, because tools validated them and the container verified its checksum. [User packages](../architecture.md#user-packages) also need their values checked. A later design defines how.

| Problem | Result |
| --- | --- |
| Different layout hash or unknown type | `VersionMismatch`. Cook again |
| Invalid offset, count or size | `CorruptData` |

### References

| Stage | An asset reference is |
| --- | --- |
| Editable | The UUID of the asset |
| Cooked | An index into the asset list of the block |
| Loaded | A `Handle<T>` to the [runtime object](#assets) |

**References are typed in every form**, so a texture field cannot receive a mesh. The cooked form uses `AssetRef<Texture>` and the editable form `AssetRefSource<Texture>`, which holds the UUID. Reading, cooking and loading also check the type of the referenced asset.

```cpp
struct TextureSlot {
    StringId                  name;
    schema::AssetRef<Texture> texture;
};

for (const TextureSlot& slot : desc.textures) {
    const Handle<Texture> texture = slot.texture.handle();
}
```

`AssetRef<T>` always occupies eight bytes. Asset and entity indices start at one, with zero reserved for null. After the listed assets have handles, the loader replaces each index in place, before anyone else sees the block. **This is the only change ever made to a cooked block.** Afterwards it is read-only and can be read from any thread.

The owner of the block keeps its assets alive, not each single reference. An `entity` field works the same way. It is an index within the file and becomes an entity handle when `world` creates the entities. An `object` field holds the permanent ID, which code looks up with [`find_object`](world.md#object-ids).

### Collecting references

Tools and the editor find all references of any object without knowing its C++ type. An `ObjectView` pairs a pointer to editable data with its type description, and `reflection` walks the fields.

```cpp
reflection::ObjectView object = document.root();

reflection::visit_asset_refs(object, [&](const reflection::AssetRefField& field) {
    dependencies.add(field.asset_id(), field.asset_type());
});
```

- Visit nested structs, fixed and growable arrays and present optional values. Skip null references.
- `AssetRefField` provides the UUID, expected asset type, field path such as `textures[2].texture`, and whether the field is `editor_only` or `on_demand`. Cooking ignores `editor_only` references.
- The visitor sees every occurrence. `collect_asset_refs` returns each asset once.
- `AssetRefField::set` replaces a reference after checking its type, for example when an asset is replaced throughout a project. The editor records this for undo.
- **Cooked blocks need no walk.** Their header already lists every referenced asset.
- Data that a schema stores only as bytes, such as script data, is invisible to this walk. The tools of its asset type must report the references inside.

The description records which types contain references, directly or nested, so all others are skipped at once.

## Components

Components are copied as raw memory in large groups. They have one struct for cooked data and live storage. Its constant `NAME` holds the full schema name, by which [`ecs`](ecs.md#registry) identifies the component.

| Allowed | Not allowed |
| --- | --- |
| Numbers, `bool`, math types, enums, flags, `string_id` | `string`, `string<N>` |
| `ref`, `entity`, `object` and `uuid` | Arrays that grow at runtime |
| `array<T>` as a [read-only array](#read-only-arrays) | `entity` fields and further arrays inside its elements |
| Fixed arrays such as `array<f32, 4>`, and `optional` values | `editor_only` fields |
| Structs that follow the same rules | |

Variable-size data that changes at runtime belongs to a **manager** in the [world data](ecs.md#world), and the component stores its ID. For example, an inventory manager owns the items, and the component holds an inventory ID. The manager's own data uses ordinary structs or assets.

IDs assigned at runtime must not be saved, because they mean nothing in the next session. Keep such fields in handwritten components. A manager whose data belongs in saves writes its own [save section](save.md#sections). When a scene has to define the content, let the component reference an asset, such as a starting inventory, from which the manager creates the live data.

### Read-only arrays

An `array<T>` in a component has any length and **never changes at runtime**. It holds what authors set per object, such as materials or the fields of a script.

```text
struct MaterialOverride { slot: string_id; material: ref<MaterialInstance>; }

component MeshRenderer {
    mesh:      ref<Mesh>;
    materials: array<MaterialOverride>;    // Empty: the materials of the mesh
}
```

- Cooking places the elements of all components of a file in [one buffer](world.md#compiled-data). The component holds a `schema::ArrayView<T>` of 16 bytes, which `view()` returns as a `Span<const T>`. An empty one points nowhere and costs nothing else.
- The component stays plain data and is copied as raw memory. Copies share the elements.
- **The component does not own the elements.** The [rules for their lifetime](ecs.md#read-only-arrays) are part of `ecs`.
- Elements can contain `ref`. All copies of a prefab share one buffer, so elements cannot contain `entity`, which differs for each copy. Use a fixed array such as `array<entity, 16>` in the component itself.
- `save` does not fit read-only arrays.
- Only components have this form. In assets, `array<T>` remains a part of the [cooked block](#cooked-blocks).

## Script APIs

An `api` declares what [scripts](scripting.md#native-functions) can use:

```text
api audio {
    func  is_playing(target: entity) -> bool [pure];
    async speak(speaker: entity, line: string_id) -> bool [on_cancel(stop)];
    event SoundFinished;
    expose Light { intensity, color }
}
```

- The generator writes the C++ declaration of each function, the conversion of its parameters and a registration table. The function itself is handwritten.
- The attributes `pure`, `global`, `on_cancel(stop)` and `on_cancel(finish)` exist only here.
- Several files can add to one `api`. Names must be unique within it.
- **Only modules made for scripts contain an `api`**, such as `script_api`. Systems themselves stay free of scripting.
- The script compiler reads the files directly, so their comments become help for authors.

## UI models

A `model` declares values that C++ systems show in the [game UI](ui.md#models):

```text
model Hud {
    health: f32;
    weapon: string_id;
    items:  array<ItemSlot> [capacity(64)];
}
```

- The generator writes the class `HudModel` with a function for each field that compares and marks changes, and a table of the fields for bindings.
- Fields can be numbers, `bool`, enums, flags, math types, `string_id`, `string<N>`, `ref` and structs of these.
- An `array<T>` needs `capacity`, which exists only here. Its memory is reserved once.
- Models are never saved or cooked. Game modules and plugins can add their own.

## Schema compiler

- `wmoge_schema_compiler` uses a small handwritten parser and does not depend on generated code, so it can be built first.
- Errors show file, line and column with the expected input.
- Output is deterministic. Unchanged files keep their timestamps.
- The [module helper](build-system.md#07-generated-code-and-retail-isolation) lists the schemas of a module. `wmoge_generate` updates the committed files, and CI checks that they are current.
- For [imports from other modules](#imports), the module helper passes the schema folders of all dependencies and marks the direct ones. The compiler reports an import from any other module with its file and line. Installed schemas serve games outside the repository in the same way.
- After a schema changes, `wmoge_generate` also updates the modules that import it.
- Provide simple syntax highlighting for VS Code.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Own small language | Types, defaults and attributes are short and readable. Needs a parser and highlighting | YAML needs no parser but several lines per field. FlatBuffers lacks our math types, editor attributes and in-place references |
| Imports follow module dependencies | Games can use engine types such as `ref<Prefab>` with the rules they know from C++. Changing a shared struct affects all modules that store it | Names without imports hide dependencies. One compilation for everything would tie plugins to the engine build |
| Names as identity | Readable and without extra IDs. A rename needs `was` | UUIDs in schemas survive renames but are noise that people copy by mistake |
| Editable and cooked forms | Tools can modify data freely, and the runtime loads without parsing. Two types to know | One form would put growable containers into the runtime or make editing awkward |
| Separate names for description and runtime object | `Texture` stays free for the handwritten class, and handles are typed by it. One more suffix to know | One name for both conflicts. Generated runtime classes would mix stored data with behavior |
| No base class for runtime assets | Direct access through typed pools without casts or virtual calls. General code works with IDs and records | A base class allows passing any asset by pointer but adds virtual calls and casts to frequent operations |
| Tables instead of code per type | Little generated code, and a fix applies to every type. Slower, which only affects tools | Generated serializers are faster but much larger |
| Cooked data never migrates | Loading stays simple and fast. Everything is cooked again after a layout change | Migration at runtime needs old layouts and code in Shipping |
| References replaced in place | Reading a reference costs nothing extra. The block must be writable while loading | A separate handle table keeps blocks constant but adds a lookup to each access |
| Components without growing data | Fast loading, compact storage and no ownership. Managers hold data that grows | Growable fields need allocation and destruction for each entity |
| Script functions in schemas | One parser and generator, and types are shared with scripts. Schemas are no longer only data | A separate file type needs a second parser and generator |
| Read-only arrays in components | Overrides of any length without managers, and components stay plain data. The buffer must outlive them | Fixed arrays waste space and limit authors. Arrays that grow need an owner for each entity |
| Text files store only changed values | Files are short and show the intent of the author. Changing a default affects existing content | Writing all fields protects old content but hides what was changed |

## References

- [FlatBuffers schema language](https://flatbuffers.dev/schema/)
