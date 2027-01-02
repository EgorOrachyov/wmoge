# WMOGE C++ style

Use **C++20**, standard mode with extensions disabled by default, ordinary headers and translation units. Defer C++ modules. Isolate compiler extensions. Add missing newer-standard functionality to core only for real needs and plan for eventual migration.

[Names](#names) · [Types](#types) · [Functions](#functions) · [Files](#files) · [Formatting](#formatting) · [Documentation](#documentation) · [Preprocessor](#preprocessor) · [Templates](#templates) · [Readability](#readability)

[Runtime containers](#runtime-containers) · [Strings and identity](#strings-and-identity) · [Errors and diagnostics](#errors-and-diagnostics)

## Names

| Symbol | Convention and examples |
| --- | --- |
| Namespaces | Shared foundations in `wmoge`, domain types in `wmoge::<module>`, lowercase snake case |
| Classes, structs, enums, enumerators, aliases, concepts | PascalCase, e.g. `RhiDevice`, `GpuBuffer`, `AssetId`, `Rgba8Unorm` |
| Interfaces | `Renderer` or `RendererInterface` when needed for clarity |
| Functions, parameters, locals, public data | `snake_case` |
| Private and protected fields | `m_capacity` |
| Static and global variables | `s_instance_count`, `g_engine` |
| Named compile-time constants | `MAX_CAPACITY`, including local `constexpr` variables. Ordinary `const` locals use `snake_case`. |
| Macros | `WG_UPPER_SNAKE_CASE` |
| Template parameters | `T`, `U`, `Key`, `Value`, `Allocator`, `Capacity`, `Components`, `Args` |

Reserve `wmoge` for shared foundations such as primitive aliases, `Span`, `Handle` and `Status`. Keep domain-specific types in their owning module’s namespace, e.g. `wmoge::ecs::World`, even when multiple modules consume them.

Treat acronyms as words in PascalCase. Omit type prefixes such as `I`, `E` and `T`. Keep names descriptive and avoid redundant prefixes. Use established abbreviations consistently.

| Terms | Meaning |
| --- | --- |
| RHI, ECS | Rendering hardware interface, entity component system |
| AABB, BVH, LOD | Axis-aligned bounding box, bounding volume hierarchy, level of detail |
| PBR, BRDF | Physically based rendering, bidirectional reflectance distribution function |
| SRV, UAV, RTV, DSV | Shader resource, unordered access, render target and depth stencil views |
| Desc, Impl, Id, Ptr | Descriptor, implementation, identifier, pointer |

## Types

Define primitive aliases in `<wmoge/core/types.hpp>` under `wmoge`. These lowercase names are an exception to alias naming. Use them consistently throughout the engine, including math. Native spellings are allowed for interoperability.

| Types | Representation and use |
| --- | --- |
| `i8 i16 i32 i64`, `u8 u16 u32 u64` | Corresponding exact-width types from `<cstdint>` |
| `f32`, `f64` | `float` and `double`, IEEE 754 binary32 and binary64 |
| `usize`, `isize` | `std::size_t` for native sizes, counts and alignment, `std::ptrdiff_t` for differences |
| `uptr`, `iptr` | `std::uintptr_t`, `std::intptr_t` for integer representations of pointers |
| `byte` | `std::byte` for raw storage. Use `u8` for numeric data |
| Built-ins | Keep `bool`, character types and `void` |

Validate widths, floating-point representation and [little-endian 64-bit target assumptions](design/core.md#environment-and-values) at compile time. Defer half precision and GPU boolean representation. Use signed arithmetic for relative or potentially negative quantities, unsigned types for masks, identifiers and bounded nonnegative values. Prefer explicit widths for file and GPU sizes, counters and dimensions. Avoid mixed signedness, unsigned underflow and negative sentinels in unsigned types.

### Structs, classes and enums

- Use `struct` for data with public fields and optional lightweight methods, operators or constructors. **Descriptors must remain aggregates** with no user-declared constructors. Prefer designated initialization for multi-field descriptors.
- Use `class` for behavior, ownership, invariants and polymorphism. Prefer private state and composition. Use friendship selectively for tightly coupled implementations. Nest types only when logically local.
- Order access as public, protected, private. Separate method and data blocks with repeated access labels as needed. Omit access labels in plain structs. Within each level, order types, constants, construction and destruction, copy/move, operators, main operations, accessors, static methods, helpers, fields and static data. Keep related methods together.
- Prefer RAII and the Rule of Zero. Use explicit `initialize()` and `shutdown()` for complex systems. Review all five special members when managing resources. Use `= default` and `= delete`. Make single-argument constructors explicit unless conversion is intentional.
- Use deterministic member defaults and constructor lists in declaration order. Exceptions require a reason such as trivial construction, interop or measured overwrite costs. Use `=` for primitives, `{}` for value initialization and aggregates, `()` for ordinary constructors. Positional math initialization is fine. Initialize null pointers with `nullptr` and empty handles with `{}`.
- Prefer shallow public inheritance for substitution and stateless interfaces. Multiple independent interfaces are fine. Avoid virtual inheritance and multiple stateful bases. Use virtual destructors for polymorphic deletion, `override` without redundant `virtual`, and `final` for deliberately closed implementations.
- Use `enum class` with an explicit underlying type. Choose `u8` or `u16` for compact enums, `u32` generally and `u32` or `u64` for flags. Match external contracts. Assign explicit persistent values. Use meaningful zero values and sentinels only where needed. Reserve `Count` for contiguous indexed enums. Represent combinations with `Flags<T>` and individual bits with enum values.

### Data layout and binary contracts

- Choose contiguous storage by batch access pattern. Use arrays of structures for whole records, structures of arrays for field-wise work and arrays of small field-wise blocks for chunked SIMD. Separate hot and cold fields. Keep high-volume records free of virtual dispatch, implicit ownership and per-record dynamic containers. Prefer handles, indices or offsets.
- Use natural alignment by default. Keep ordinary `Vec3` at 12 bytes. Separate packed storage from aligned SIMD or GPU types where useful. Isolate intrinsics and use selective cache-line alignment to prevent false sharing.
- Specify deterministic, versioned little-endian cooked layouts with fixed widths, IEEE 754 floats, explicit padding, alignment and `u8` or `u32` booleans. **No C++ bit-fields in layout-sensitive structures.** Use integer masks and shifts. Never persist runtime handles, pointers or platform-dependent sizes. Avoid these in GPU data and avoid packing directives.
- Generate or share CPU/shader declarations. Follow the [matrix layout and spatial conventions](design/math.md#conventions). Validate size, alignment and offsets at compile time, including against shader layouts. Allow separate representations when access patterns differ.
- Prefer trivially copyable and destructible records. Check the exact traits and standard layout where required. Use bulk copies only for compatible representations with valid object lifetimes, `memcpy` for disjoint ranges and `memmove` for overlap. Avoid redundant initialization before full overwrite. Apply the same validity rules to [direct loading](architecture.md#generation-and-loading) and memory mapping.

## Functions

Use action-oriented snake case, traditional return syntax and descriptive parameter names. Use `on_` for hooks and callbacks, `_impl` selectively behind public wrappers and `_async` for async variants unless scheduling is intrinsic.

| Intent | Vocabulary |
| --- | --- |
| Lifecycle | `create/destroy`, `initialize/shutdown`, `allocate/deallocate`, `acquire/release`, `register/unregister` |
| Content and IO | `load/unload`, `import/export`, `compile`, `cook`, `read/write`, `serialize/deserialize` |
| State and work | `update`, `reset`, `clear`, `build`, `execute`, `submit` |
| Access | `get_` expects presence, `find_` allows absence, `try_` allows ordinary failure, `has_` checks existence |
| Predicates | Positive `is_`, `has_`, `can_`, `should_`, `supports_`, `requires_`, `contains` |

Use `get_width()` and `set_width()` for properties, conventional `size()`, `data()`, `empty()` or `length()` for containers and math. Prefer meaningful operations such as `resize()` over mechanical accessors.

- Pass cheap types, handles and views by value, larger inputs by `const T&`, required mutable objects by `T&` and optional borrows by `T*` or `const T*`. Express transfers with owning types or deliberate consuming moves.
- Order context, inputs, configuration, mutable inputs, outputs and defaults. Keep related parameters together. Skip `in_`, use `out_` for outputs and reserve `inout_` for ambiguity. Prefer direct returns and named multi-result structs. Document the owner, valid lifetime and invalidation conditions of borrowed views returned by public APIs.
- Keep overloads semantically consistent. Allow predictable defaults and obvious boolean setters. Prefer enums, flags or descriptors for ambiguous booleans and long independent argument lists.
- Use west const, const locals and const queries. Provide const and mutable access where needed. Omit top-level const on value parameters in declarations and value returns.
- Use `[[nodiscard]]` when ignoring a result likely indicates a bug. Discard intentionally with `static_cast<void>`. Use `constexpr` naturally, `consteval` for mandatory compile-time work and `noexcept` for guaranteed contracts, particularly moves and swaps.
- Keep trivial accessors in class definitions. Use `inline` where linkage requires it. Leave optimization to the compiler unless measurements justify forcing it. Prefer free functions for independent algorithms and namespaces over static-only utility classes.

## Runtime containers

Apply the [runtime allocation contract](engineering.md#runtime-contract) to runtime modules even when hosted by the editor. Runtime constructors, copy operations and overloaded operators must never allocate heap memory implicitly. Keep development-only dependencies behind adapters.

| Facility | Runtime policy |
| --- | --- |
| Standard values and utilities | Allow `std::array`, `bitset`, `span`, `string_view`, `optional`, `variant`, tuples, pairs, traits, concepts, bits, memory lifetime utilities, iterators, invocation, reference wrappers, numeric conversion, time and math where both operation and payload comply. |
| Conditional use | Check algorithm, ranges and formatting implementations for allocation, lifetime and cost. Stable algorithms and merges can allocate. Use standard atomics, mutexes, locks and condition variables deliberately. Create threads under controlled infrastructure initialization. |
| Excluded | Allocating STL containers and strings, streams, regex, filesystem paths, `std::function`, `any`, standard smart pointers, futures, promises, packaged tasks, `async`, direct standard allocators and allocating formatting or conversion. Keep PMR out of runtime APIs. |
| Development only | Editor and tool internals may use allocating STL outside WMOGE tracking. Track all WMOGE-managed allocations in non-Shipping builds, including development code. Use WMOGE types and views across runtime boundaries. |

Use `Span<T>` as an alias of `std::span<T>` for borrowed sequences and `usize` for general sizes and capacities. Implement core storage internally. Introduce specialized containers for demonstrated needs.

| Type | Storage |
| --- | --- |
| `std::array<T, N>` | Exactly N live inline elements |
| `FixedArray<T, N>` | Variable live count in bounded inline storage, no overflow allocation |
| `ArrayBuffer<T>` | Variable live count over borrowed bounded storage, including scratch. Keep element lifetime distinct from storage ownership. |
| `Array<T>` | Contiguous owning storage with an explicitly injected allocator that outlives it. No global default or unbound state. |
| `SmallArray<T, N>`, `PagedArray<T>` | Optional inline or paged variants when justified. Explicit storage transitions. |

**Only explicit capacity requests may grow an array.** Construction binds the allocator without allocating. `reserve(n)` provisions the requested capacity. When capacity must grow, `reserve` may allocate new storage, relocate live elements and release the old storage. This invalidates existing borrows. Never use allocator-level `realloc`, silent power-of-two rounding or geometric growth. Keep physical page granularity separate. Any capacity helper must make growth explicit and caller-controlled. `resize` changes the live range only. `push_back`, `emplace_back` and `append` never grow backing storage. Account separately for element behavior.

- Keep unused capacity unconstructed. Enforce required insertion capacity in every build. Offer recoverable `try_push_back` and `try_emplace_back` without fallback. Validate overflow, range and alignment. Use checked indexing and optional `try_get`. Document pointer, reference and iterator invalidation.
- Use `size/capacity/empty/full`, `data/front/back`, `begin/end`, `pop_back`, ordered `remove_at` and unordered `remove_swap`. `clear` retains capacity. `release` frees owned storage. Support standard C++20 iterators and ranges, contiguous where applicable. Use lowercase interoperability aliases such as `value_type`, `size_type` and `const_iterator`.
- Make dynamic owners move-only with explicit `clone(allocator)` or `copy_from`. Move construction transfers storage and allocator. Require compatible domains for cheap move assignment. Make cross-domain relocation explicit. Fixed containers follow element capabilities. Views and handles copy cheaply.
- Design for bulk operations. Restrict overwrite paths to suitable types, establish lifetimes and publish only initialized elements after successful writes. Bound stack use. Synchronize structural changes externally, publish stable reads and partition writes or batch worker results.
- Use the [Core hash table contracts](design/core.md#hash-tables) for `HashMap` and `HashSet` with injected WMOGE allocation, explicit reserve and no unexpected growth or rehash during bounded insertion. Review header-only exposure explicitly. Use `contains/find/get`, `insert/emplace`, `insert_or_assign` and `remove`. Omit associative `operator[]`.
- Consider sorted flat maps, sets and cooked views for read-mostly data. Use standard bitsets first, specialized bit storage and sparse sets as needed. Ring buffers reject overflow by default. Allow overwrite only by explicit policy. Reserve intrusive links for stable storage. Design concurrent queues separately.

## Strings and identity

Use UTF-8 in `char` throughout source, content, tools and engine. Use `byte` for binary data. Convert encodings at API boundaries. String lengths count bytes. Delegate Unicode normalization, shaping and text processing to dedicated utilities and libraries.

- `StringView` aliases `std::string_view`. Borrow literals, fixed strings and development strings implicitly only within their lifetime. Views need not be terminated. Use `const char*` for guaranteed terminated interop initially.
- Spell `FixedString<N>` explicitly. Store N text bytes plus a guaranteed terminator inline. Check assignment, append and conversion from views. Fail explicitly on overflow, preserving contents where practical. Only deliberate truncation APIs may truncate, respecting UTF-8 boundaries. Never silently truncate paths or IDs.
- Use dynamic strings in tools initially. Give variable-length runtime UI, localization and dialogue dedicated storage. Format into bounded caller or scratch buffers with explicit overflow handling, locale independence and compile-time checks where practical. Follow the [Core formatting API](design/core.md#formatting-and-logging) and verify backend allocation behavior before adoption. Keep builders storage-controlled.
- **Convert identifier-only text to IDs or indices at compile time or during cooking whenever possible.** `StringId` is a trivially copyable 64-bit hash only, identical in all builds. Use `"base_color"_sid` with `consteval` and explicit `StringId::from_string(text)` for dynamic input, including Shipping. Never hash implicitly or repeatedly in hot loops.
- Hash exact, case-sensitive UTF-8 bytes without implicit normalization. Prefer lowercase ASCII snake case for authored names. Reserve zero for empty input and guard against nonempty names mapping to zero. Use the [versioned FNV-1a 64 contract](design/core.md#strings-and-identity) across tools, platforms and compile-time and runtime paths. Restrict `std::hash` to ephemeral use. Choose content fingerprints, DDC keys and integrity mechanisms separately.
- No mandatory registration, original text, locks or allocation in ID construction. Validate known collisions during development and reject ambiguous cooked names with origins. For exact untrusted text comparisons verify the text. An optional injected development `StringIdRegistry` combines offline names with explicit dynamic registration. Fall back to numeric display. Check Shipping artifacts for unnecessary names.
- Use 128-bit `Uuid` and strong `PersistentId<T>` wrappers for `AssetId` and `ObjectId`. Share an asset identity domain across categories initially. Preserve UUIDs across renames and moves. Defer generation and text conversion from the initial Core API. When needed, generate through established facilities, primarily in tools. Reserve all-zero for null. Specify stable binary order and explicit canonical lowercase hyphenated text conversion. Runtime generation is for genuinely persistent objects.
- Use UTF-8 paths, forward slashes, explicit normalization and relative or absolute semantics. Preserve case without assuming platform sensitivity. Prefer manifest identifiers and package locations in retail.

## Errors and diagnostics

Disable exceptions in first-party C++, including editor and tools. Keep exception translation on the exception-enabled dependency side of isolated adapters. No exception may cross into the engine or across plugin boundaries. Avoid exception-dependent operations such as unchecked optional access.

| Situation | Contract |
| --- | --- |
| Expected absence or predicate | Use nullable borrows, `Optional<T>` (alias of `std::optional<T>`) or `bool` for simple outcomes. |
| Recoverable failure without a value | Return four-byte, trivially copyable `[[nodiscard]] Status` wrapping a common `StatusCode : u32`. Default success is zero. Write `return StatusCode::Ok;`. |
| Value or failure | Use inline `[[nodiscard]] Result<T>`. Support move-only values. Construct T only on success. Avoid `Result<void>` and nested statuses. |
| Invalid external input | Validate bounds, arithmetic, format and compatibility in every build. Return specific failures with context. |
| Programming error or fatal condition | Assert invariants extensively. Enforce safety-critical checks even in Shipping. Terminate when safe recovery is impossible. |

Use explicit boolean tests, `is_ok()` and `is_error()`. Inspect a status with `get_code()`. Allow implicit conversion from status codes, never arbitrary integers or booleans. A result accepts only genuine failures as errors. Reject success without a value. Guard incorrect value access in every build. Keep subsystem-specific details outside the common enumeration until justified.

Example using a hypothetical device API.

```cpp
/** @brief Describes a vertex buffer allocation. */
struct VertexBufferDesc {
    u32 vertex_count = 0; ///< Number of vertices.
    u32 stride       = 0; ///< Bytes per vertex.
};

[[nodiscard]] Result<BufferHandle> create_triangle_buffer(Device& device, u32 stride) {
    constexpr u32 VERTEX_COUNT = 3;

    const VertexBufferDesc desc{
        .vertex_count = VERTEX_COUNT,
        .stride       = stride,
    };

    WG_TRY(validate(desc));
    return device.create_buffer(desc);
}
```

`WG_TRY` is the deliberate early-return macro for status expressions. Evaluate once, preserve the original failure and optionally record allocation-free development propagation context. Check results explicitly, propagate `result.status()` on failure and use `result.value()` on success. Keep lifecycle states separate from operation status. Async completion preserves status and valid diagnostic context across threads. Distinguish cancellation, completion and success. Define dependent work behavior and never publish partial results.

| Mechanism | Failure behavior |
| --- | --- |
| `WG_ASSERT` | Development invariant, active in Debug and Development. No required side effects. Break into an attached debugger and terminate if execution continues. |
| `WG_VERIFY` | Evaluate exactly once and enforce in all builds. Fatal on failure. |
| `WG_ENSURE` | Evaluate and return a boolean in every build. Report recoverable unexpected failures, optionally in Shipping. |
| `WG_PANIC`, `WG_UNREACHABLE`, `WG_NOT_IMPLEMENTED` | Always fatal with defined behavior. Return a status for expected unsupported functionality. |
| `WG_DEBUG_BREAK` | Platform debugger interruption |

Keep required bounds and capacity checks in public memory-sensitive operations. Reserve internal fast paths for established bounds, lifetimes and synchronization. Configure expensive validation, memory guards, thread and backend checks independently. Assertion diagnostics include expression, optional message, source, thread and available job/frame context, with optional stack capture.

**Exactly three log levels** — `WG_LOG_INFO`, `WG_LOG_WARNING`, `WG_LOG_ERROR`. Use categories, compile-time severity filters, runtime category filters, lazy arguments, bounded allocation-free formatting and thread-safe collection. Keep profiling and tracing separate. Limit Shipping output and sensitive details. Retain errors, configure warnings and make info optional.

Keep status types independent of logging and dynamic messages. Report once where useful context exists. Preserve root causes, suppress repeated failures and collect independent tool validation errors through diagnostic sinks. Expected absence and cancellation need no error log. Fatal handling uses a separate, non-returning emergency path with fallback output, no required allocation, IoC or initialized logger, recursion protection and no indefinite waits. Avoid full shutdown after critical corruption.

## Files

Follow the [module layout](engineering.md#projects-and-modules). Use English snake case for directories and filenames, kebab-case for Markdown and established names such as `README.md` and `CMakeLists.txt`. Avoid spaces and unusual characters.

| Files | Convention |
| --- | --- |
| C++, C | Matching stems for `.hpp/.cpp` and `.h/.c` |
| Inline, private, forward declarations | `.inl`, `_internal.hpp`, `_fwd.hpp` |
| Tests | `_test.cpp`. Reserve `_bench.cpp` for future module benchmarks. |
| Generated C++ | `.generated.hpp`, `.generated.cpp` |
| Scripts, CMake helpers | `generate_project.py`, `wmoge_module.cmake` |
| Settings, other configuration | `game.cfg`, `frame_graph.yaml` |
| Schemas, scripts, script data | `mesh_desc.wgschema`, `door_logic.wgscript`, `pistol.wgdata` |
| Games, plugins | `night_shift.wgame`, `encounters.wgplugin` |
| Texture, mesh and material assets | `brick_albedo.wgtexture`, `brick_wall.wgmesh`, `brick_wall.wgmaterial` |
| VFX and screen effects | `door_sparks.wgvfx`, `night_vision.wgscreenfx` |
| Localization and fonts | `hud.wgloc`, `guide.wgfont` |
| Game UI | `pickup.wgui`, `tutorial.wguistyle`, `prompt.wguishader` |
| Animation | `nurse.wgskeleton`, `nurse_walk.wganim`, `nurse.wganimgraph`, `locker_grab.wganimpair` |
| Audio | `footstep.wgsound`, `hospital_ward.wgbank`, `anna.wgvoice`, `hospital.wgmusic` |
| Physics | `wooden_chair.wgshape`, `wet_wood.wgsurface`, `nurse.wgphysskeleton` |
| Scenes, regions and prefabs | `scenes/hospital/scene.wgscene`, `service_hall.wgregion`, `security_door.wgprefab` |
| Saves | `slot_1.wgsave`, `autosave_1.wgsave` |
| Package roots | `game.wgroots` |

Use lowercase `snake_case` stems and the listed extensions for native assets under `assets/`. Preserve original formats under `sources/`. The [asset design](design/asset.md#files) lists the [folders](design/asset.md#folder-layout) and all extensions, including those of packages.

Use the project banner on first-party C++ files with the applicable copyright year. Preserve existing notices. The identifier below refers to the [WMOGE Source Available License](../LICENSE.md).

```cpp
// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------
```

- Use `#pragma once` and self-contained headers. Include direct dependencies without relying on transitive includes, order or PCH. Shared shader headers may need guards.
- In source files include the corresponding header first. Then group private `"storage/pool.hpp"`, public `<wmoge/core/types.hpp>` (even within a module), third-party, standard and unavoidable platform headers. Separate groups with blank lines and sort each alphabetically. Respect mandatory external ordering. Never traverse `../`.
- Forward-declare where a complete type is unnecessary. Match original declarations. Never manually declare standard types. Only forward-declare external types with explicit support. Introduce module-owned `*_fwd.hpp` selectively. Optional module umbrellas serve consumers. Internally use specific headers and avoid a global umbrella or shared base header.
- One primary responsibility per header. Group related types. **Keep a class implementation in one matching source file** in declaration order. Extract independent types when responsibilities diverge. Keep private helpers near the top. Small templates stay in headers. Include substantial template definitions from a matching `.inl` at the end of its parent header only.
- Public headers must never include private implementation headers. Isolate native and third-party details in private code except deliberate public dependencies or interop. Keep include paths target-local. Resolve cycles by moving definitions, extracting genuine contracts or revisiting boundaries.
- Generate deterministic, clearly marked files through the build graph. Fix readability and formatting in the generator. Generated output is exempt from manual style checks. Use normal public and private include conventions. Keep optional PCH private, stable and build-managed. Measure PCH or unity builds before adoption. Retain a CI build without PCH and check standalone headers.

## Formatting

Use the repository's LLVM-based [format configuration](../.clang-format). Pin clang-format 23.1.1 in CI and match it locally where practical. In VS Code, select clang-format with style `file`. Check handwritten first-party C++ and exclude generated and vendored files. Review conventions the formatter cannot enforce, including required braces and comment content.

- Four spaces for indentation and continuations, no tabs, 120 columns. Indent namespace contents. Keep one blank line inside namespace boundaries, between logical groups, between class or struct definitions and before subsequent access labels. Group related one-line functions in headers without intervening blank lines. Align access labels with the class declaration. No initial blank lines in other blocks, consecutive blank lines or trailing whitespace. End files with a newline.
- Attach opening braces and use `} else {`. Always brace control flow, even single statements. Allow compact short in-class functions, empty bodies and single-expression lambdas. Expand other functions, loops and blocks. Indent case labels, scope case locals and mark intentional `[[fallthrough]]`.
- Bind pointers and references left (`const T&`). Space control keywords, binary operators, assignments, range-for colons and inheritance colons. Keep calls, parentheses, brackets, angle brackets, logical negation and direct list braces tight.
- Align consecutive data declarations, assignments, macros and trailing comments within groups. Do not align function declarations or cross blank lines or comment blocks. Leave at least one space before trailing comments. Preserve manual comment wrapping.
- When calls or signatures wrap, break after `(`, use one argument or parameter per line and put `)` on its own line before any suffix, semicolon or attached brace. Align parameter names within a group.
- Allow a short single constructor initializer inline. For multiple initializers and wrapped base lists put the colon on the continuation line, align entries and end each preceding entry with a comma. Keep empty bodies as `{}`.
- Use multiline enums. Put multiline designated fields on separate lines, align assignments and keep closing braces separate. Use trailing commas in enums and multiline initializers.
- For substantial expressions break after assignment, lead continuations with binary operators or `?` and `:` and align operands. Put `template<typename T>` on its own line. Indent nested preprocessing directives before the hash.
- Limit paired `clang-format off/on` comments to small regions where manual layout matters, such as matrices and lookup tables.

## Documentation

**Write only essential documentation. Keep implementation comments near zero.** Use clear names and structure first. Add `//` only for genuinely unclear behavior or a useful reference. For shaders, BRDFs and other published algorithms, cite the paper, equation, page or tutorial close to the implementation. Put longer research notes in the design. Preserve third-party attribution.

- Give public classes, structs, enums, interfaces and concepts a concise `/** ... */` block with `@brief`. Document plain data fields with trailing `///<`, including units or special values where relevant. Move long field contracts above the field. Document enumerators, aliases, private types and files only where useful. Explain nontrivial public macros.
- Document functions selectively, including essential virtual contracts. Skip obvious methods, getters and operators. Document once on the public declaration. Mention implementation differences only where needed.
- Use American English, third-person present tense, sentence case and periods. Use `@` tags with single spaces. Use `@param`, `@param[out]`, `@param[in,out]`, `@tparam`, `@return`, `@pre`, `@post` and `@warning` only as needed. Use `@par` for significant ownership, lifetime, thread safety, synchronization or complexity guarantees. Add short usage examples when they clarify an important contract. Skip author, date and version metadata.
- Keep separators rare. Close named and anonymous namespaces with comments and label substantial `#endif` boundaries. Remove commented-out code. Persistent `TODO(#123)`, `FIXME(#123)` and `HACK(#123)` require tracked issues. Reserve `NOTE` and `PERF` for exceptional explanations.
- Generate the public API reference by default. Exclude private and generated implementations, dependencies, tests, benchmarks and application entry points. Defer Doxygen groups until the module set warrants them.

## Preprocessor

Prefer language features. Use `WG_` macros for preprocessing, portability, diagnostics, profiling and approved reflection or shader interoperability. Avoid macros for ordinary constants, special members, accessors, operators, aliases and other boilerplate.

| Core header | Responsibility |
| --- | --- |
| `environment.hpp` | Normalize platform, architecture, compiler frontend, ABI, feature detection and compiler-specific attributes |
| `config.hpp` | Shared generated CMake settings and validated build and feature switches |
| `types.hpp` | Primitive aliases and representation checks |

- Separate `WG_PLATFORM_*`, `WG_ARCH_*`, `WG_COMPILER_*` and `WG_ABI_*`. Distinguish compiled instruction support from runtime hardware. Use `WG_HAS_*` for capabilities, `WG_USE_*` for selected integrations and independent `WG_ENABLE_*` switches for assertions, logging, profiling, memory tracking, validation and editor support.
- Define boolean switches as 0 or 1. Select exactly one of `WG_BUILD_DEBUG`, `WG_BUILD_DEVELOPMENT`, `WG_BUILD_SHIPPING`. Test the feature directly with `#if`. Reserve `defined()` for external definitions and overrides. Enable undefined identifier warnings where supported and reject incompatible settings with `#error`.
- In handwritten and generated files shared with Shipping, guard non-retail includes, declarations, implementations and metadata with `#if WG_ENABLE_NON_RETAIL`. This switch is 1 in Debug and Development and 0 in Shipping. Keep [cooked layouts](design/build-system.md#07-generated-code-and-retail-isolation) independent of the switch.
- Use target definitions for module options. Propagate public and ABI-sensitive configuration consistently. Prefer CMake-selected platform sources, then `if constexpr` for suitable generic branches. Minimize conditional signatures and nesting.
- Evaluate arguments at most once, parenthesize expressions, fully qualify symbols and delegate behavior to C++. Wrap multi-statement macros in `do { ... } while (false)` with a caller semicolon. Avoid hidden allocation, synchronization, scope pollution or control flow. Prefix helpers with `WG_DETAIL_` and immediately `#undef` temporary macros.
- Keep required side effects out of assertions and disabled logging or profiling. Use [`WG_PROFILE_*`](design/core.md#profiling) for instrumentation. See [errors and diagnostics](#errors-and-diagnostics) for the approved macro contracts.
- Prefer standard attributes and `std::source_location`. Centralize extensions, justify optimization hints and guarantee any asserted compiler assumptions. Define export and import macros per [binary boundary](architecture.md#modules-and-linkage). Isolate shader macros and verify CPU/GPU layouts, including matrices and padding.

## Templates

- Generalize for actual consumers. Use `typename`, ordinary type names such as `Array<T>` and descriptive parameters without prefixes. Allow natural defaults and limited deduction when the type is clear. Specify precision and storage deliberately. Use math aliases such as `Vec3`, `Mat4`, `Vec3d`, `Vec3i` and `Vec3u`.
- Apply constraints selectively to the operations that need them. Prefer matching standard concepts. Name domain concepts by capability, e.g. `Serializable`. Use `template<Serializable T>` for simple constraints, leading `requires` for dependent or complex ones and trailing `requires` for member-specific conditions. Reserve abbreviated templates for simple utilities.
- Use `static_assert` for invariants with actionable messages as needed. Prefer `if constexpr` and constrained overloads over SFINAE or intricate specialization chains. Keep necessary specializations visible and discoverable. Specialize standard entities only where permitted.
- Use standard `_t` and `_v` forms. Custom traits use `IsComponent<T>` and `is_component_v<T>` (an exception to constant naming), or metadata such as `ResourceTraits<T>`. Prefer external traits or free functions for customization so data stays independent of infrastructure.
- Type non-type parameters explicitly, e.g. `usize Capacity`, unless intentionally generic. Use descriptive packs, fold expressions and perfect forwarding only when needed. Never repeatedly consume the same argument. Keep generic lambdas local and simple.
- Use CRTP selectively for meaningful reuse. Choose static or runtime dispatch according to the boundary. Limit policy combinations, factor type-independent code into source files and measure build time and binary size before explicit instantiation. Defer compile-time strings until required.

## Readability

- Keep each function coherent. Review functions around 40–80 lines, consider decomposition beyond that and reconsider nesting beyond three levels. These are prompts for review, never hard limits. Prefer guard clauses, early returns, `break` and `continue`. Drop redundant `else` after termination. Keep failure paths obvious, preserve diagnostics and avoid duplicated cleanup.
- Declare one initialized variable per statement near first use. Keep scopes narrow. Prohibit shadowing and enable warnings. Use descriptive names, allowing short indices, coordinates, `lhs/rhs`, `src/dst`, iterators and recognizable mathematical or paper notation.
- Use `auto` moderately for obvious or cumbersome types. Spell out representation-sensitive types. Make borrows visible with `auto&`, `const auto&` and `auto*`. Use structured bindings when names clarify meaning. Avoid accidental copies.
- Prefer range loops, indices when needed and iterators for position-sensitive work. Prefer prefix increments unless the previous value matters. Use `while (true)` for indefinite loops. Choose standard algorithms and ranges when clearer. Avoid opaque chains and dangling views.
- Test booleans and pointers directly, compare numbers explicitly and use `nullptr`. Put the variable first in comparisons. Avoid nested ternaries, hidden assignments, empty statements and comma operators outside conventional loops. Reserve `goto` for justified low-level cases. Bound recursion cost and depth.
- Name meaningful constants in the narrowest scope. Use `0.5f`, `1.0`, `1ull << 40`, `1'000'000` and `0xFFFF'FFFFu`. Use lowercase suffixes except standalone `L`, uppercase hex digits and separators every three decimal or four hex digits where useful. Compare floats exactly only when justified. Choose absolute or relative tolerances per operation.
- Use C++ casts exclusively. Validate representability before narrowing. Prefer `std::bit_cast` for compatible representations. Restrict reinterpretation and const removal to exceptional cases. Disable native RTTI. Never use `dynamic_cast`, `typeid` or `std::type_index`.
- Keep operators predictable. Default comparisons only for meaningful member-wise semantics and define ordering only when useful. Avoid implicit conversions. Allow explicit boolean conversion for handles, optionals, and unambiguous results.
- Prefer captureless lambdas. Local immediate callbacks may use default captures. Explicitly capture stored or asynchronous callbacks, move ownership where needed and guarantee borrowed lifetimes. Capturing `this` does not extend lifetime.
- Use anonymous namespaces for source-local helpers and `detail` for header internals. Never use `using namespace` directives in first-party headers. Prefer selective declarations and useful aliases in sources. Limit broad imports to narrow scopes such as literal usage.
- Make expensive copies, allocations, waits, IO, synchronization and resource work visible. Choose algorithms and layout first, reduce work, movement and synchronization, then profile. Justify specialized optimizations and abstractions by concrete responsibilities. Remove unused code, includes, temporary prints, experiments and `#if 0` blocks before integration.
