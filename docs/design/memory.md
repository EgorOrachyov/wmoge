# Core memory management

[Core](core.md) · [Runtime contract](../engineering.md#runtime-contract) · [Retirement boundaries](../engineering.md#retirement-boundaries)

**Status** — Approved design.

## Storage model

Memory infrastructure belongs to L0 `core`. Headers live under `wmoge/core/memory/`. Native heap and virtual memory operations stay private to Core, independent of L1 Platform. Separate storage ownership, borrowed ranges and live C++ objects. Releasing storage never runs arbitrary destructors.

```mermaid
flowchart TD
    Heap[SystemAllocator] --> Block[Borrowed MemoryBlock]
    VM[Private virtual memory] --> Pages[PageAllocator]
    Pages --> Block
    Pages --> Scratch[ScratchAllocator]
    Pages --> Typed[Typed paged pools]
    Block --> Linear[LinearAllocator]
    Block --> Slots[PoolAllocator]
```

Arrows show backing storage. The owner of a block keeps it alive and exclusively available to the allocator using it. Page consumers return pages after their last use. The [typed pool directory](core.md#handles-and-typed-pools) has separate persistent storage.

### MemoryBlock

`memory_block.hpp` defines a 16-byte, standard-layout, trivially copyable aggregate.

```cpp
struct MemoryBlock {
    byte* data = nullptr;
    usize size = 0;
};
```

The fields describe writable storage and its byte extent. A nonempty block requires a non-null address. Default construction yields an empty block. Provide `empty()`, explicit boolean conversion, `as_span()` and `subblock(offset, size)`. Validate subranges without overflow in every build. Copying or partitioning a block transfers no ownership. Use `Span<const byte>` for borrowed read-only bytes.

## Individually released storage

`allocator.hpp` defines the non-copyable, non-movable `Allocator` interface. Bind it explicitly by reference. Keep it at a stable address until every allocation is returned. Its public nonvirtual operations share validation and failure handling. Implementations supply private virtual `try_allocate_impl` and `deallocate_impl` and have a virtual destructor.

| Public operation | Contract |
| --- | --- |
| `allocate(size, meta)`, `allocate(size, alignment, meta)` | Return uninitialized `void*` storage or enter the emergency fatal path |
| `try_allocate(size, meta)`, `try_allocate(size, alignment, meta)` | Return storage or null on allocation failure |
| `deallocate(ptr)` | Release through the originating instance. Null is a no-op |

`DEFAULT_ALIGNMENT` is `alignof(std::max_align_t)`. Require positive sizes and nonzero power-of-two alignment. Violations are programming errors in every build. Stronger alignment is permitted. Check sizes, products, offsets, padding and header overhead before use. Unsupported over-alignment, unrepresentable extents, hard limits and exhaustion are allocation failures. Never retry implicitly, fall back, reallocate in place or log expected failure. Validate allocator mismatches and invalid releases where supported. Arbitrary invalid pointers cannot safely be diagnosed by reading preceding memory.

```cpp
void* storage = allocator.try_allocate(
    bytes, 64, WG_ALLOC_META("mesh vertices"));

if (!storage) {
    return StatusCode::OutOfMemory;
}

// End all object lifetimes and borrows before release.
allocator.deallocate(storage);
```

`allocation_meta.hpp` provides `AllocationMeta` and `WG_ALLOC_META(label)`. Pass explicit metadata even through container reservation. Capture the original caller's `std::source_location` and a static-lifetime label without allocating. The disabled form retains the call signature and omits the label expression and location.

### SystemAllocator

`system_allocator.hpp` defines `SystemAllocator final : public Allocator`. Construction takes an optional `MemoryDomainId` defaulting to root. `get_domain()` returns that immutable binding. Application-owned instances are immediately usable, thread-safe and support cross-thread release. Multiple instances share native heap infrastructure and accounting. There is no global default instance.

Use private aligned native heap operations on Windows, Linux and macOS. Store the original native address and requested byte count immediately before the aligned user address. This minimal header remains in Shipping so pointer-only deallocation can return the exact charge. Detailed tracking extends it in diagnostic builds. Account for header alignment as well as payload alignment.

### Typed storage

`memory_utils.hpp` exposes `allocate_storage<T>(allocator, count, meta)` and `try_allocate_storage<T>(allocator, count, meta)` returning `T*`. Require positive counts, check `count * sizeof(T)` and request `alignof(T)`. Construct no elements. Use `allocator.deallocate(ptr)` after ending live element lifetimes.

Use standard C++20 lifetime facilities such as `std::construct_at`, `std::destroy_at` and `std::destroy_n`. Establish valid array storage before typed pointer arithmetic, including over inline or borrowed byte storage. A cast alone cannot establish every required lifetime. Use byte offsets for raw slots until the applicable lifetime rules permit typed access. Prefer trivially destructible scratch data. Defer combined object allocation helpers and custom relocation traits.

## Domains and budgets

`memory_domain.hpp` and `memory_budget.hpp` define domain identities, descriptors and limits. Bind each system or page allocator to its domain. No implicit thread-local selection or label lookup occurs on the allocation path.

| Type or function | Meaning |
| --- | --- |
| `MemoryDomainId` | Stable `u32` registry index. Zero identifies the root |
| `MemoryBudget` | `usize soft_limit` and `hard_limit` in bytes. Zero means unlimited |
| `MemoryDomainDesc` | Static-lifetime name, existing parent and budget |
| `memory::register_domain(desc)` | Return `Result<MemoryDomainId>` during single-threaded initialization |
| `memory::get_domain_stats(id)` | Snapshot of current bytes, peak bytes and allocation count where enabled |

Use a fixed registry of 256 domains initially, including root. Register parents first. Keep IDs, parent relationships and budgets stable for the engine lifetime. Reject invalid registration without changing the hierarchy. Applications define subsystem domains.

Charge requested system heap bytes and provisioned virtual memory bytes once at the backing provider. Each charge contributes to the selected domain and every ancestor. Parent totals already include descendants. Do not charge distributed pages, occupied slots or scratch allocations again. These limits bound accounted backing bytes. Native allocator overhead, alignment padding, tracking headers and physical residency are separate concerns.

### Concurrent enforcement

Use one accounting mutex initially. Synchronize only counter reservations and updates. Ordinary suballocations never take this lock.

1. Under the lock, check every ancestor for arithmetic overflow and sufficient hard-limit headroom. If any check fails, change nothing. Otherwise reserve the entire charge across the chain.
2. Release the lock before native allocation or commitment. Roll back the reservation on failure. Concurrent requests may conservatively see an outstanding reservation.
3. On success account for completed allocation and peak usage. Report a soft crossing once outside the lock. Rearm after usage falls back within the threshold.
4. Save the charge before freeing native storage. Return it to the same domain and ancestors under the lock after native release.

Hard enforcement uses synchronized current charges in every build, independent of statistics and logging. Never make admission decisions from deferred snapshots. A rejected required request is fatal. Recoverable callers can defer, degrade or return a failure.

## Tracking and bootstrap

`allocation_tracker.hpp` and `allocation_stats.hpp` provide process-wide diagnostics through `wmoge::memory`. Keep one implementation in the engine binary. Constant-initialized state supports allocation and release before any explicit configuration. No tracker operation may recursively allocate through the tracked allocator.

- In Debug and Development, extend the system header with intrusive live-list links, alignment, allocator identity, domain, sequence ID, label and source location. Use synchronized shards selected by address. Sequence IDs distinguish allocations even when addresses are reused.
- Track each virtual reservation and its committed extent separately. Keep the reservation record outside inaccessible pages. Account for page backing once. No header per acquired page or per suballocation.
- Count hard limit rejections and native failures of system allocators and page provisioning in the backing counters.
- Track operations, failures, peak usage and bulk reclamation locally for pages, pools, linear and scratch allocators. Keep local counters free of global tracker calls. Read them at synchronized boundaries. Separate requested, reserved, committed, occupied and free bytes where measurable.
- Initially omit thread and frame IDs, event history, call stacks, guards, poisoning and individual suballocation traces. Preserve label and location storage until reports finish, including across module unload boundaries.

`initialize_tracking(desc)` configures the existing tracker without dropping bootstrap records. `get_stats()` exposes backing and logical counters separately. `get_allocation_sequence()` provides a checkpoint. `report_leaks_since(sequence)` reports surviving newer allocations. A survivor can still be intentional. `report_leaks()` enumerates outstanding allocations and returns their count at quiescent shutdown. Avoid normal allocation and output under tracker locks. `shutdown_tracking()` releases configured diagnostic resources after reporting.

During steady-state execution, flag unexpected system allocations and page provisioning in non-Shipping builds. Distinguish frame work from concurrent budgeted streaming through an explicit execution context. This small thread-local Core value states whether the current work may allocate from the heap and whether it may [block on files](io.md#files-and-blocking-operations). A frame index cannot identify the allocating workload. Jobs owns propagation when execution moves between workers.

Use `ExecutionScope` from `wmoge/core/execution_context.hpp` to install an `ExecutionContext` for one chunk. Its destructor restores the previous context. Read `get_execution_context()` for diagnostic checks. All permissions default to allowed outside a scope. `allow_frame_data` is for [tweakables](debug-ui.md#tweakables) and [debug draw](debug-draw.md#threads). Background tasks lack it. Shipping omits diagnostic thread-local storage.

| Behavior | Debug and Development | Shipping default |
| --- | --- | --- |
| Hard limits, minimal heap header and required checks | Active | Active |
| Detailed allocation records and leak reports | Active | Omitted |
| Local aggregate statistics | Active | Optional, off |
| Soft threshold and forbidden allocation diagnostics | Active | Off |

## Pages and virtual memory

`page_allocator.hpp` exposes a non-copyable, non-movable `PageAllocator`. An engine page is a logical allocation unit. Its size may span many native pages. The allocator reserves a contiguous address range for its maximum page count and provisions an initial prefix. This keeps addresses stable without repeated backing allocations.

```cpp
PageAllocator pages;
WG_TRY(pages.initialize({
    .page_size      = 64 * 1024,
    .page_alignment = 64,
    .initial_pages  = 128,
    .max_pages      = 1024,
    .domain         = scratch_domain,
}));
```

`PageAllocatorDesc` requires a positive maximum, an initial count at most that maximum and a positive page size divisible by the native page size. Requested alignment defaults to `alignof(std::max_align_t)`, must divide the logical page size and must be satisfied by the base address. Reject unsupported alignment and overflowing reservations. The example uses 64 KiB pages. Workloads select their own size.

| Operation | Contract |
| --- | --- |
| `initialize(desc)` | Return `Status`. Reserve the range and provision initial pages. Release partial resources on failure |
| `provision(count)` | Return `Status`. Add accessible pages within the maximum and domain budget. Publish only successfully provisioned storage |
| `acquire()`, `try_acquire()` | Return a `MemoryBlock` from the free list. Exhaustion is fatal or returns an empty block, respectively |
| `release(page)` | Return an exact acquired page to its provider after all users retire. Check range and page boundary |
| `page_size()`, `capacity()`, `available()`, `used()` | Size in bytes and counts of provisioned, free and acquired pages |
| `shutdown()` | Require all pages returned. Release the reservation and its budget charge |

Use an intrusive free list in available pages. Synchronize O(1) acquisition and release with a per-instance mutex. Permit cross-thread return. Coordinate provisioning as a separate slow operation during initialization or budgeted streaming. Ordinary acquisition never grows storage. Release neither clears nor decommits pages.

For example, reserving 1,024 pages of 64 KiB reserves 64 MiB of address space. Provisioning 128 charges 8 MiB. Acquiring 32 uses 2 MiB of that provisioned storage without another budget charge.

### Private native operations

Keep native page size, allocation granularity, reservation, commitment and release under `src/`. Use `VirtualAlloc` and `VirtualFree` on Windows and `mmap`, `mprotect` and `munmap` on Linux and macOS. Reserve inaccessible storage first. Enabling access does not guarantee physical residency or eliminate first-touch faults. Defer partial decommit until a concrete reclamation need arises. No OS headers or public virtual memory API escape Core.

## Specialized allocators

These concrete allocators have stable addresses, no copy or move operations and exclusive mutation by the owner. None implements the individually released `Allocator` interface. Ordinary operations use no global accounting lock, per-request metadata or heap fallback. Follow the [shared validation rules](#individually-released-storage) and synchronize external readers before reclaiming storage.

### LinearAllocator

`linear_allocator.hpp` binds a borrowed `MemoryBlock` and starts at offset zero. `allocate(size, alignment)` and `try_allocate(size, alignment)` align the actual address and advance by padding plus size. Use default raw alignment when omitted. Failure leaves the cursor unchanged. Empty backing is valid and the default.

`capacity()`, `used()` and `remaining()` report bytes. Used bytes include padding. Remaining bytes precede any padding for the next request. `reset()` invalidates all borrows and restores the cursor in O(1) without clearing or releasing storage. `reset(storage)` starts over with another block. Keep bump arithmetic in the allocator. Defer stack allocators and marker rollback.

### PoolAllocator

`pool_allocator.hpp` binds a `PoolAllocatorDesc` with `storage`, `slot_size` and `slot_alignment`. Align the initial slot and compute a checked stride accommodating both the payload and an intrusive free-list pointer. Build the free list once. `slot_size()` describes the requested payload. `capacity()`, `used()` and `available()` count slots.

`allocate()` and `try_allocate()` take a free slot in O(1). Exhaustion is fatal or returns null. `deallocate(ptr)` returns a slot in O(1), checking ownership and boundaries. Null is a no-op. No growth, bulk reset, object construction or generation tracking. [Typed pools](core.md#handles-and-typed-pools) manage their own slot metadata.

### ScratchAllocator

`scratch_allocator.hpp` binds a `PageAllocator&` without acquiring a page. `allocate(size, alignment)` and `try_allocate(size, alignment)` bump a local cursor. When space runs out, acquire an available page and link it through a small in-page header. Existing allocations never move. Requests must fit in a single page after header and alignment. Reject oversized requests before acquiring a page. Never provision implicitly.

`used()` includes allocation padding and excludes page headers and unused tails. `page_count()` counts acquired pages. `reset()` and destruction return all pages in O(page count). Defer persistent local page caches and batch acquisition. The provider must outlive the scratch allocator.

A worker may produce data for another worker through an explicit synchronization boundary. The owner of the operation or frame epoch controls reset after every consumer finishes. Keep worker assignment, job dependencies and retirement policy outside Core.
