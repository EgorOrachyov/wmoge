# Core

[Architecture](../architecture.md#runtime-layers) · [Runtime contract](../engineering.md#runtime-contract) · [Memory](memory.md) · [Build system](build-system.md)

**Status** — Approved design.

## Scope and dependencies

`core` is one L0 runtime module under `engine/code/runtime/core/`. It has no engine dependencies. Public headers live under `include/wmoge/core/` and share namespace `wmoge`. Use the same API in the engine, plugins, tools and external games. Export compiled entry points through `WG_ENGINE_API`. [Dependency decisions](../dependencies.md#core-integrations) cover the selected integrations.

Core supplies values, storage, generic ownership and diagnostics. Keep native memory, debugger, emergency output and termination primitives private under `src/`, apart from the [`report_emergency`](#errors-and-emergency-diagnostics) entry point. Public OS services, clocks and threads belong to Platform, scheduling to Jobs, math and SIMD to Math, service composition to DI and GPU instrumentation to RHI. Resource owners decide residency, retention and retirement.

```mermaid
flowchart TD
    Containers[Containers and typed pools] --> Memory[Memory]
    Memory --> Errors[Status and Result]
    Errors --> Emergency[Emergency diagnostics]
    Emergency --> Base[Environment, types and utilities]
    Logging[Logging] --> Formatting[Formatting and strings]
    Logging --> Memory
    Formatting --> Errors
    Profiling[Profiling macros] --> Base
```

Arrows show permitted internal dependencies. `Status` alone needs no diagnostics. `Result<T>` uses the emergency path for invalid access. Memory and emergency reporting must work without the logger, formatter, profiler or service container.

## Process lifetime

Application bootstrap coordinates facilities explicitly. There is no Core facade, service locator or global default allocator. Limit shared process state to diagnostics, profiling and memory accounting. Keep one instance of each facility across binary boundaries.

1. Emergency reporting and [bootstrap tracking](memory.md#tracking-and-bootstrap) work from the first allocation. Construct application-owned system allocators, register domains and configure tracking.
2. Initialize logging with a borrowed allocator and sink, then start application services. Tracy follows its client lifecycle independently.
3. Retire workers and outstanding uses, then destroy dependent services. Stop log producers, drain and shut down logging. Release remaining owned storage before inspecting leaks and shutting down tracking. Keep allocators and diagnostic string storage alive through their last use.

## Environment and values

`environment.hpp` has no includes. It detects the current compilation target from predefined macros. Generated `config.hpp` includes it and selects build policy. Generated `export.hpp` remains independent. Follow the [build matrix](build-system.md#04-compiler-policies-and-configurations) and [preprocessor conventions](../coding-style.md#preprocessor). CMake enforces supported compiler versions. Reject unknown or incompatible target combinations at compile time.

| Family | Public suffixes or names | Contract |
| --- | --- | --- |
| `WG_PLATFORM_*` | `WINDOWS`, `LINUX`, `MACOS` | Exactly one |
| `WG_ARCH_*` | `X64`, `ARM64` | Exactly one |
| `WG_COMPILER_*` | `MSVC`, `CLANG`, `GCC` | Exactly one frontend. AppleClang also sets `WG_COMPILER_APPLE_CLANG` |
| `WG_ABI_*` | `MSVC`, `ITANIUM` | Exactly one. clang-cl selects Clang and the MSVC ABI |
| `WG_HAS_*` | `SSE2`, `NEON`, `AVX2` | Translation unit capabilities. Optional instruction paths still need runtime dispatch |
| Compiler extensions | `WG_FORCE_INLINE`, `WG_NO_INLINE`, `WG_RESTRICT` | Use only where justified. Prefer standard attributes |

Define boolean switches as 0 or 1. `types.hpp` provides the [primitive aliases](../coding-style.md#types) and verifies eight-bit bytes, exact integer widths, IEEE 754 binary32 and binary64, little-endian byte order and 64-bit pointers, sizes, differences and pointer integers.

| Header | Public contract |
| --- | --- |
| `span.hpp`, `optional.hpp` | `Span<T, Extent>` aliases `std::span` with dynamic extent by default. `Optional<T>` aliases `std::optional`. Validate external bounds and check presence before access |
| `flags.hpp` | `Flags<E>` stores one unsigned underlying value for a scoped enum. Accept an enum implicitly. Use `from_bits`, `bits`, `empty`, `has`, `has_any`, `has_all`, `set`, `remove` and `clear`. Support equality and bitwise union, intersection and XOR |
| `numeric.hpp` | `try_add`, `try_subtract` and `try_multiply` for unsigned integers, `try_narrow` for checked integer conversions |
| `alignment.hpp` | `is_valid_alignment`, `is_aligned` for addresses and sizes, `try_align_up` and `try_align_down` for sizes. Require nonzero power-of-two alignment |

Checked arithmetic takes the output last, returns `bool` and preserves the output on failure. Support constant evaluation where possible. Use standard C++20 traits, bit operations, movement and lifetime facilities directly.

## Errors and emergency diagnostics

Follow the [error handling conventions](../coding-style.md#errors-and-diagnostics). Use nullable borrows or `Optional<T>` for expected absence. Neither status propagation nor error construction logs or allocates.

| Header | API and invariants |
| --- | --- |
| `status.hpp` | `StatusCode : u32` has one success, `Ok = 0`. `[[nodiscard]] Status` defaults to success, accepts a code implicitly and occupies four bytes in every build. Keep it trivially copyable and standard layout. Provide `get_code()`, equality, `is_ok()`, `is_error()` and explicit boolean conversion |
| `result.hpp` | `[[nodiscard]] Result<T>` stores an inline union discriminated by `Status`. Construct from a value or genuine failure. Support move-only values. Provide the same success tests, `status()` and reference-qualified `value()`. Guard success without a value and failed value access in every build |
| `try.hpp` | `WG_TRY(expression)` evaluates a status or code once and returns the original failure from a function returning `Status` or `Result<T>`. Extract results explicitly |

Keep the common vocabulary small. Distinguish `OutOfMemory`, `OutOfCapacity` and arithmetic `Overflow`. `SystemError` reports that the OS refused an operation. `Cancelled` reports that the owner withdrew it before it finished. For stored data, `VersionMismatch` reports an unknown or unsupported format and `CorruptData` damaged or inconsistent contents. `NotFound`, `AccessDenied`, `EndOfData` and `DiskFull` describe files and other stored items. `Unsupported` reports that the hardware or driver lacks a required capability and `DeviceLost` that the [GPU device ended](rhi.md#device-loss). Add codes for concrete shared failure modes. Keep operational state, warnings, diagnostic context and subsystem details separate. Exclude default-constructed results, references, `void`, nested results and status payloads. Use `to_string(StatusCode)` for a static name with an unknown fallback.

```cpp
WG_TRY(validate(desc));

auto result = create_buffer(desc);
if (!result) {
    return result.status();
}
use_buffer(result.value());
```

`assert.hpp` and `panic.hpp` provide the following macros. Evaluate active conditions once. Evaluate optional messages only on failures that use them. Support literals independently of formatting. Bounded formatting may enrich reports when available.

| Mechanism | Debug and Development | Shipping default |
| --- | --- | --- |
| `WG_ASSERT` | Fatal on failure | Omit condition and message |
| `WG_VERIFY` | Fatal on failure | Same |
| `WG_ENSURE` | Return the condition and report failure once per call site | Return the condition without reporting or storing a reporting flag |
| `WG_PANIC`, `WG_UNREACHABLE`, `WG_NOT_IMPLEMENTED` | Always fatal | Same |
| `WG_DEBUG_BREAK` | Interrupt an attached debugger | No-op |

Fatal handling guards against recursion, gathers available context into bounded stack storage, attempts native output without unbounded waits, interrupts an attached debugger in diagnostic builds and terminates if execution continues. Recursive failure takes the shortest termination path. When several threads fail together, the first one reports and the others wait up to one second for it before terminating. Never depend on heap allocation, normal logging, unwinding or application shutdown. Strip expression text, locations and unnecessary details in Shipping. Required bounds, capacity and input checks remain active.

`emergency.hpp` exposes `report_emergency(StringView)` for the [Platform crash handler](platform.md#crash-handling). It writes one bounded message as a line through the same native output and returns. It must be safe inside a signal or exception handler, so it never allocates, formats, waits on locks or terminates. Ordinary code uses logging instead.

## Containers and ownership

Use [typed storage and lifetime utilities](memory.md#typed-storage) and the [runtime container rules](../coding-style.md#runtime-containers). Constructors bind dependencies without heap allocation. Allocators outlive their owners. Synchronize structural mutation externally and publish stable read phases. Copying a view or handle never transfers ownership. Prefer values and pools. Defer `ScopedPtr<T>` until a consumer justifies exclusive heap ownership.

### Arrays

Under `containers/`, `fixed_array.hpp`, `array_buffer.hpp` and `array.hpp` share contiguous iteration, standard lowercase container aliases, `size`, `capacity`, `empty`, `full`, `data`, `front`, `back`, `begin`, `end`, `as_span`, checked indexing and nullable `try_get`. Only the first `size()` slots contain live elements.

| Type | Storage and lifetime |
| --- | --- |
| `FixedArray<T, N>` | Positive inline capacity. Copy or move only live elements as supported by `T`. Moving empties the source |
| `ArrayBuffer<T>` | Bind aligned raw `MemoryBlock` storage. Capacity is the number of whole elements that fit. Move-only. Destroy elements before the backing owner reclaims storage. Moving leaves the source empty and unbound |
| `Array<T>` | Bind an explicit `Allocator&`. Move construction transfers storage and leaves the source empty with its allocator. Move assignment requires the same allocator instance. `release()` destroys elements and frees storage |

Only `Array::reserve(n, meta)` and `try_reserve(n, meta)` grow storage. Requests within capacity do nothing. Growth provisions exactly `n` slots, relocates live elements and invalidates all borrows. Budget for overlapping old and new storage. Recoverable failure returns a `Status` and preserves the original array. Use `copy_from(source)` for explicit copying into sufficient existing capacity from a disjoint span.

- `push_back` and `emplace_back` return `T&`. Their `try_` variants return `T*` or null. Check capacity before consuming arguments. `try_append` rejects insufficient capacity without partial insertion.
- `resize` value-initializes added elements or destroys removed elements. `pop_back` destroys the last element. `clear` destroys all live elements and retains storage. Required operations enforce bounds and capacity in all builds.
- Insertion preserves existing element addresses. `remove_at` shifts successors in order. `remove_swap` fills the hole from the last element. Discard borrows to removed or relocated elements.

### Hash tables

`containers/hash_map.hpp` and `containers/hash_set.hpp` expose move-only `HashMap<K, V, Hasher, Equal>` and `HashSet<K, Hasher, Equal>`. Use `Hash<K>` from `hash.hpp` and standard equality by default. Equal keys must hash equally. Keep hashing and comparisons allocation-free. Keys are immutable while stored.

Bind an allocator explicitly. `reserve` and `try_reserve` establish the exact logical entry limit. The backend may reserve additional physical slots. No implicit allocation or rehash during bounded insertion. Existing keys remain accessible at capacity. `clear` retains storage and `release` frees it.

Use `contains`, `find`, `remove` and iteration. Map `get` requires presence. Omit associative indexing. Map `insert` and `emplace` preserve existing values, while `insert_or_assign` replaces them. Return the value pointer and an insertion flag. Recoverable exhaustion returns a null pointer. Set `insert` reports whether a key was added and `try_insert` uses `Result<bool>` to distinguish exhaustion. Required insertion fails fatally on exhaustion. Treat structural mutation as invalidating borrows and iterators. Never rely on iteration order.

Both tables wrap [`unordered_dense`](../dependencies.md#recoverable-hash-table-reservation). A failed `try_reserve` preserves the original values and index without exceptions. The physical layout and general-purpose hash algorithm are not part of the contract and may change.

### Completion queues

`containers/completion_queue.hpp` exposes `CompletionQueue<T>` for a trivially copyable completion record. It delivers results from many producer threads to one consumer. [IO](io.md#asynchronous-requests) and [Jobs](jobs.md#background-tasks) share it.

| Operation | Contract |
| --- | --- |
| `initialize(desc)` | Allocate the fixed capacity and set an optional notification function |
| `try_reserve(count)` | Producer side. Reserve space for future results or change nothing |
| `publish(value)` | Producer side. Consume one reservation, then call the notification function. Never fails or waits for the consumer |
| `poll(destination)` | Copy available results into a span and return their count. Release their space |
| `wait(timeout)` | Block until a result is available. Never call it from a job or frame work |
| `drain(visitor)` | Wait until every reservation is published and every `publish` call has finished, including its notification. Hand each remaining result to the visitor so its owner can release what it holds |

Use a mutex and condition variable. Set `CompletionQueueDesc<T>::notify` to a nonblocking `void(void*, T) noexcept` function when notification is needed. It runs on the producer thread, outside the lock, and receives the borrowed context and a copy of the published record. By then the consumer may already have polled the original.

The object cannot be copied or moved. One thread at a time may consume. Always drain before destruction, because a producer can still be inside `publish` after its result was polled. Destruction with outstanding reservations, unread results or active `publish` calls is fatal in every build.

## Strings and identity

Apply the [UTF-8 and identity rules](../coding-style.md#strings-and-identity). Count bytes throughout. Keep dynamic runtime strings, interning and Unicode processing outside the initial API.

| Header | Contract |
| --- | --- |
| `string_view.hpp` | `StringView` aliases `std::string_view`. It borrows bytes and need not be terminated |
| `fixed_string.hpp` | `FixedString<N>` stores N usable bytes plus a terminator. Expose read-only `data`, `c_str`, `view`, implicit view conversion, `size`, `capacity`, `empty`, `full`, equality and `clear` |
| `string_id.hpp` | `StringId` is a standard-layout, trivially copyable 64-bit value. Use `"base_color"_sid` at compile time, explicit `from_string` for dynamic text and `from_hash` for validated stored IDs. Provide `hash`, `is_null`, explicit boolean conversion, equality and ordering |
| `uuid.hpp` | `Uuid` holds a 128-bit persistent value. `PersistentId<T>` keeps identity domains distinct. All-zero is null. `format.hpp` writes the canonical text. Defer generation and parsing |

`FixedString` construction from a view is explicit. `assign`, `append` and `push_back` enforce capacity. Their `try_` variants return false and preserve contents on overflow. Compare strings of any capacity by content. Keep the final terminator after every modification. Individual bytes may form part of a multibyte character. Callers ensure valid UTF-8.

**StringId algorithm.** Empty input maps to zero. For nonempty input start at `14695981039346656037`, XOR each unsigned byte into the accumulator, then multiply by `1099511628211` modulo 2⁶⁴ (FNV-1a 64). Hash exact bytes without case conversion, normalization or the literal terminator. Reject a nonempty name mapping to zero. Keep the same algorithm across tooling, constant evaluation and runtime. Version it with cooked formats.

ID construction retains no text and requires no registration, locks or allocation. Reject known collisions during cooking with both origins. Compare original bytes when untrusted text requires exact identity. Display the numeric hash when names are unavailable. Keep table hashing and content fingerprints independent.

## Checksums

`checksum.hpp` exposes `u64 compute_checksum(Span<const byte>)`, the 64-bit XXH3 hash with seed zero. The result is identical on all platforms and may be persisted. Empty input is valid. Hash the stored bytes, before any decompression or parsing.

Use it to detect accidental damage in packages, saves and [rebuildable files](io.md#safe-writes). It offers no protection against deliberate changes. Keep it separate from `Hash<K>` for tables and `StringId` for names. Keep xxHash private to one source file. Defer incremental hashing.

`Fingerprint compute_fingerprint(Span<const byte>)` returns the 128-bit XXH3 hash in canonical byte order. Use it where equal hashes mean equal content, such as cache keys and builds.

## Handles and typed pools

`handle.hpp` implements the [handle and pool identity rules](../architecture.md#handles-and-pools). `Handle<Tag>` stores a private 32-bit index and 32-bit generation. Zero generation is null. Index zero is usable. Generation one begins the first lifetime. Expose equality, hashing, `is_null` and explicit boolean conversion. Only pool infrastructure constructs live identities. A matching bit pattern from another pool cannot establish ownership.

| Type under `containers/` | Storage |
| --- | --- |
| `FixedPool<T, N, Tag = T>` | Embedded metadata and stable slots. No allocation or fallback |
| `BoundedPool<T, Tag = T>` | Bind an `Allocator&`. The first `reserve` or `try_reserve` allocates exactly the requested slots at once. Use it when the capacity is fixed at startup |
| `Pool<T, Tag = T>` | Bind a `PageAllocator&` for stable slots and an `Allocator&` for the page directory. Use explicit `reserve` or `try_reserve` with allocation metadata |

The optional tag lets `Pool<VulkanTexture, Texture>` return `Handle<Texture>` without exposing a backend type. All pools are non-copyable and non-movable. **A pool without slots is valid and empty**, so owners hold it as a plain member without `Optional`. `release` destroys all objects and frees the slots, as does destruction. It also resets generations, so drop old handles first. Manage slot metadata separately from object storage. A `BoundedPool` with slots never grows. For `Pool`, the first reservation allocates the directory for the provider's maximum page count. Subsequent growth only acquires provisioned pages. Only the backing provider may explicitly expand under the streaming contract. Round capacity to complete pages. On failure preserve capacity and live objects.

- `emplace` constructs before publishing a handle. `try_emplace` returns null on exhaustion. Neither grows storage. Query `size`, `capacity`, `available`, `empty` and `full`.
- `is_valid` checks range, occupancy and generation. `find` allows absence. `get` and `destroy` enforce validity in every build. Synchronize readers with destruction. Growth preserves borrows.
- `destroy` invalidates the handle and destroys the object before reuse. Advance generation and recycle slots in FIFO order. Permanently retire exhausted generations. `clear` destroys live objects and preserves generation history and capacity. Destruction releases owned pages.
- `for_each` visits live handles and objects in O(capacity). Do not mutate structure during traversal. Resource owners transfer state needed for deferred retirement before destroying a slot. Defer packed and reference-counted variants.

## Formatting and logging

`format.hpp` exposes compile-time-checked `FormatString<Args...>` and bounded locale-independent output. Support common numeric and text values, statuses, IDs and diagnostic handle representations. No hidden allocations, runtime format strings or exception dependency.

| Operation | Contract |
| --- | --- |
| `format_to(buffer, format, ...)` | Write into `Span<char>`, including room for the terminator. Return a borrowed view excluding it. Insufficient capacity is fatal |
| `try_format_to(buffer, format, ...)` | Return `Result<StringView>` with `OutOfCapacity` on overflow. Leave a terminated empty string when space permits |
| `format<N>(format, ...)`, `try_format_to(destination, format, ...)` | Produce a `FixedString<N>` or report `Status` for a fixed destination |

`format_to` is a function object. A plain function would lose overload resolution to the unbounded `std::format_to` whenever an argument comes from namespace `std`, such as a `StringView`.

`log.hpp` exposes `WG_LOG_INFO`, `WG_LOG_WARNING` and `WG_LOG_ERROR` with a `LogCategory`, format and arguments. Filter by compiled severity and category before evaluating arguments. Categories use static names, atomic enablement and minimum level, with one definition for shared categories. No registration is required.

```cpp
WG_LOG_INFO(LOG_ASSETS, "Loaded {} assets", count);
WG_LOG_ERROR(LOG_CORE, "Initialization failed: {}", status);
```

`log::initialize(LogDesc)` borrows an allocator and one `LogSink` and preallocates a bounded queue (default 1,024 records). Format outside the lock. Each record owns its message, initially 512 bytes including termination. Only diagnostic output may truncate, with a marker at a UTF-8 boundary. Drop on full queue or producer lock contention and account through `log::dropped_messages()`.

A designated consumer calls `log::flush()` explicitly. Call `LogSink::write(const LogMessage&)` outside the lock. Level, category, text and optional source location are borrowed for the callback. Keep metadata valid until drained, including before module unload. Stop producers before `log::shutdown()` drains remaining messages. Outside the initialized interval, discard ordinary logs and attempt emergency output for errors. Avoid recursive logging.

## Profiling

`profile.hpp` wraps Tracy directly when enabled. Use static, null-terminated names, no dynamic formatting and no required argument side effects. Place each function or named zone on its own source line. Keep scopes on their originating thread. Prefer batch and phase boundaries to per-object instrumentation.

| Macro | Use |
| --- | --- |
| `WG_PROFILE_FUNCTION()` | Enclosing function, closed automatically on return |
| `WG_PROFILE_SCOPE(name)` | Named lexical region |
| `WG_PROFILE_FRAME()` | One marker per completed main application frame |
| `WG_PROFILE_THREAD(name)` | Name a thread during initialization. The name is copied and may be dynamic |
| `WG_PROFILE_VALUE(name, value)` | Numeric plot sample. Signed integers and smaller unsigned values use the signed 64-bit channel. Unsigned 64-bit values use double and may lose integer precision above 2⁵³ |

Use one on-demand client per process. Isolate, budget and measure its allocations and overhead with and without a connection. Defer allocation event forwarding, historical aggregation and overlay integration. RHI owns [GPU scopes and timestamps](rhi.md#profiling-and-statistics).

## Configuration defaults

| Facility | Debug | Development | Shipping |
| --- | --- | --- | --- |
| Assertions and expensive validation | On | On | Off |
| Detailed allocation tracking | On | On | Off |
| Aggregate statistics | On | On | Optional, off |
| CPU profiling | Optional, off | On | Optional, off |
| Minimum log severity | Info | Info | Error |
| Source locations in diagnostics | Included | Included | Omitted |

Disabled instrumentation retains no unnecessary storage, strings or argument evaluation. Shipping retains required checks, hard memory budgets, fatal handling and restricted error messages. Keep profiling, statistics and tracking independent. See [build configuration](build-system.md#04-compiler-policies-and-configurations) for generated switches.
