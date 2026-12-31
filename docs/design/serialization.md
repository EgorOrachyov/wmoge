# Serialization

[Architecture](../architecture.md#schemas-and-generated-data) · [Schema](schema.md) · [IO](io.md) · [Core](core.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`serialization` is one small L2 runtime module under `engine/code/runtime/serialization/`. It turns bytes from files into checked data and back. It depends on `core` and `schema`. Public headers live under `include/wmoge/serialization/` and use namespace `wmoge::serialization`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `cooked_file.hpp` | Free functions | File with one [cooked block](schema.md#cooked-blocks) |
| `byte_reader.hpp` | `ByteReader` | Checked reads from memory |
| `byte_writer.hpp` | `ByteWriter` | Checked writes to memory |

The module neither opens files nor allocates. Callers read files through [`io`](io.md) and provide all memory. It has no services.

| Concern | Owner |
| --- | --- |
| Reading and writing YAML and JSON, creating cooked blocks | [`serialization_tools`](schema.md#scope-and-dependencies), development only |
| Validation of cooked blocks, references | [`schema`](schema.md#cooked-blocks) |
| Packages, DDC entries, compression | `asset` |
| Settings files | [`config`](config.md) |

[Save games](save.md) use their own format, because they must survive game updates, unlike cooked data.

## Cooked files

A cooked file stores one block outside a package. The first user is the cooked project descriptor.

| Header field | Purpose |
| --- | --- |
| Magic value | Recognize the file type |
| Format version | Version of this header |
| Block size and alignment | Check the file size and the memory it is read into |
| Checksum | [XXH3 of the block](core.md#checksums) |

The header is 32 bytes. The block follows at the next multiple of its alignment, which is at most 64.

```cpp
// memory holds the whole file and is aligned to COOKED_FILE_ALIGNMENT.
const Result<Span<byte>> block = serialization::open_cooked_file(memory);
WG_TRY(block.status());
const Result<const ProjectDesc*> project = schema::open_block<ProjectDesc>(block.value());
```

- `open_cooked_file` checks the header, size and checksum, then returns the block inside the same memory. `schema` checks type, layout and offsets next. The data is read in place.
- `write_cooked_file(block, destination)` writes the header and block, whose alignment it takes from the [block header](schema.md#cooked-blocks). `get_cooked_file_size(block)` returns the space it needs.
- Files are little-endian and identical on all supported platforms.
- Cooked files are uncompressed. Large data belongs in packages.

## Byte reader and writer

Use them for handwritten formats that are not schema data, such as package tables and pipeline caches.

```cpp
serialization::ByteReader reader(bytes);
const u32              magic = reader.read_u32();
const u32              count = reader.read_u32();
const Span<const byte> table = reader.read_bytes(usize{count} * ENTRY_SIZE);
WG_TRY(reader.status());
```

- `ByteReader` borrows a `Span<const byte>` and `ByteWriter` a `Span<byte>`. Neither grows.
- Provide fixed-width integers, floats, `StringId`, `Uuid`, raw bytes, alignment and position. Read and write structures field by field, never as raw memory with padding.
- **The first error stays.** Later reads return zero or an empty span and never leave the buffer. Check `status()` once before using the values.
- Callers check that counts are plausible and multiply without overflow before using them as sizes.
- Data is little-endian. Unaligned positions are allowed.

## Failures and constraints

| Problem | Result |
| --- | --- |
| Wrong magic value, size or checksum | `CorruptData` |
| Unknown format version | `VersionMismatch` |
| Reading past the end | `EndOfData` |
| Writing past the end | `OutOfCapacity` |
| Memory not aligned as required | `InvalidArgument` |

All functions work on any thread. Reader and writer objects belong to one thread at a time. The checksum detects damage, not deliberate changes. See [user packages](../architecture.md#user-packages).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| No file access or allocation | Works with asynchronous reads, packages and tests alike. Callers write a few more lines | Loading from a path is convenient but ties the module to `io` and hides blocking |
| YAML only in development modules | No parser in Shipping. Runtime data arrives cooked | YAML at runtime is slower and adds code to every game |
| Error state in the reader | Short parsing code that stays safe. Callers must check once | A result for each read is stricter but makes every format unreadable |
| Uncompressed cooked files | No dependency on `compression`. These files are small | Optional compression repeats what packages already do |
| Fixed-size writer | No hidden allocation. Callers must know or estimate the size | A growing writer needs an allocator and growth rules |
