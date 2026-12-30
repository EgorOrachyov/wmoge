# Compression

[Architecture](../architecture.md#runtime-layers) · [Core](core.md) · [Jobs](jobs.md) · [Dependency audit](../dependencies.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`compression` is one L1 runtime module under `engine/code/runtime/compression/` and depends only on `core`. It compresses and decompresses independent blocks of memory. Public headers live under `include/wmoge/compression/` and use namespace `wmoge::compression`. Codec headers stay private.

| Header | Contents |
| --- | --- |
| `codec.hpp` | `Codec` identifiers and limits |
| `compression.hpp` | Block compression and decompression in every build |
| `high_compression.hpp` | Slow, dense compression for Debug and Development |

The module consists of free functions without state, threads or allocation. It needs no service.

| Concern | Owner |
| --- | --- |
| Block tables, sizes, codec choice and file formats | `asset`, save systems and the DDC |
| Reading and scheduling | `io`, `jobs` and the consumer |
| Checksums | [Core](core.md#checksums) |
| Texture and mesh encoding | Asset processors |

Exclude streaming, dictionaries, encryption and a shared container format.

## Codecs

`Codec` is a `u8` enumeration with persistent values.

| Value | Codec | Use |
| --- | --- | --- |
| 0 | `None` | Data that does not shrink, copied unchanged |
| 1 | `Lz4` | Everything else initially |

Store the codec with each block, along with its compressed and original size. LZ4 blocks contain neither size. Never reuse a value. Reject unknown values as `VersionMismatch`, because they usually come from a newer format.

Add Zstd or another codec when real packages show that size matters more than decompression speed. The API and stored fields stay the same.

## Operations

```cpp
const Status status = compression::decompress(
    block.codec,
    compressed.as_span(),
    destination.subspan(block.offset, block.original_size));
```

| Function | Contract |
| --- | --- |
| `decompress(codec, source, destination)` | Return `Status`. The destination size must equal the original size exactly. Stored sizes that cannot form a block are `CorruptData` |
| `get_max_compressed_size(codec, size)` | Return `Result<usize>`, the destination size that always suffices |
| `get_workspace_size(codec)` | Bytes of temporary memory for `compress`, aligned to `DEFAULT_ALIGNMENT`. Zero if the codec needs none |
| `compress(codec, source, destination, workspace)` | Return `Result<usize>`, the compressed size |
| `compress_high(codec, source, destination, workspace)` | Same result format with a denser, much slower search. `get_high_workspace_size` gives its workspace |

- **Memory.** Callers provide every buffer. Source, destination and workspace must not overlap. The LZ4 workspace takes about 16 KiB, or 256 KiB for `compress_high`. Use job scratch or reusable storage. The larger workspace does not fit a default [scratch page](jobs.md#rules-for-job-code), so tools raise the page size.
- **Small destinations.** If the output does not fit, compression returns `OutOfCapacity`. Offer a destination smaller than the source, and store the block as `None` on failure. This is an ordinary result.
- **Untrusted input.** Decompression never reads or writes outside the given spans, even for malformed data. Return `CorruptData` if decoding fails or produces a different size. The destination contents are then unspecified and must not be used.
- **Sizes.** Accept blocks of up to 64 MiB. Empty input is valid for `None` only. Compression returns `InvalidArgument` for unsupported sizes and for a small or misaligned workspace.

All functions are safe to call concurrently with separate buffers.

## Using blocks

**Split large data into independent blocks.** Consumers can then decompress blocks as separate [background tasks](jobs.md#background-tasks) and read only the part they need. Start with 256 KiB blocks. LZ4 looks back at most 64 KiB, so larger blocks save little space, while much smaller ones compress worse.

**Decompress into ordinary cached memory.** LZ4 copies from its own earlier output, so it reads the destination. Uncached or write-combined GPU upload memory makes this extremely slow. Decompress to CPU memory first and copy, unless the staging memory is cached.

**Check before decompressing.** Store a [checksum](core.md#checksums) of the compressed bytes and verify it first. LZ4 can decode some damaged data without noticing.

A typical streaming path reads compressed blocks with [`AsyncIo`](io.md#asynchronous-requests), submits a decompression task when the read completes and integrates the result when that task completes.

## Shipping

Shipping contains decompression and `compress`, so games can compress saves. `compress_high` belongs to cooking. Guard its header and separate source file with [`WG_ENABLE_NON_RETAIL`](build-system.md#07-generated-code-and-retail-isolation) and confirm that the slow LZ4 encoder is absent from Shipping binaries.

Both compressors produce the same format, and one `decompress` reads both.

## LZ4 integration

Use the vendored LZ4 1.9.4 as a private static library without source changes.

- Call the variants that take an external state, `LZ4_compress_fast_extState` and `LZ4_compress_HC_extStateHC`, and `LZ4_decompress_safe`. The simple functions place their state on the stack or heap.
- Use HC level 12. Levels 10 and above also allocate about 64 KiB internally by default. Define `LZ4HC_HEAPMODE=0` for the library to place this on the stack, which fits the [512 KiB worker stacks](jobs.md#workers-and-scheduling).
- Convert sizes to `int` only after checking the block limit.

Compressed bytes may change with the LZ4 version or level. Include both in cooking cache keys, and never compare compressed output to decide whether content changed.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| LZ4 with extensible codec identifiers | Already vendored and very fast to decompress. Packages are larger than with Zstd | Zstd saves space but decompresses several times slower and adds a dependency before there is content to measure |
| Independent blocks only | Parallel decompression and partial reads. Consumers define their own formats | A shared container would fix a format before the asset design. Streaming prevents parallel decompression |
| Fast compression in Shipping, dense compression in development | Games can compress saves without shipping cooking code | Decompression alone excludes compressed saves. Shipping everything adds unused code |
| Checksums in Core using XXH3 | Available to every module, fast and stable across versions. Adds xxHash | Placing it here forces the module on uncompressed data. CRC-32C needs no dependency but has only 32 bits and several versions to maintain |
| Exact original size required | Detects mismatched metadata and truncated output | Accepting larger destinations hides errors |
| Free functions without a service | No state to own or inject | Codec objects add indirection without a second implementation |

## References

- [LZ4 block format](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)
- [xxHash](https://github.com/Cyan4973/xxHash)
