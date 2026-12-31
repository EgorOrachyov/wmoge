# IO

[Architecture](../architecture.md#runtime-layers) · [Platform](platform.md) · [DI](di.md) · [Runtime contract](../engineering.md#runtime-contract)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`io` is one L1 runtime module under `engine/code/runtime/io/` and depends on `core`, `di` and `platform`. It owns every file handle in the engine. It maps virtual paths to native ones and performs budgeted asynchronous reads and safe file replacement. Public headers live under `include/wmoge/io/` and use namespace `wmoge::io`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `path.hpp` | Free functions | Virtual path validation, joining and splitting |
| `file_system.hpp` | `FileSystem` service | Roots, open files, metadata and blocking operations |
| `file_writer.hpp` | `FileWriter` | Blocking writes to files that grow |
| `async_io.hpp` | `AsyncIo` service | Requests, scheduling and IO threads |
| `completion.hpp` | `Completion`, `CompletionQueue` | Result record and its [Core queue](core.md#completion-queues) |
| `io_services.hpp` | — | [Service declaration and registration](di.md#module-integration) |

`io` moves bytes and knows nothing about their meaning.

| Concern | Owner |
| --- | --- |
| Packages, manifest, residency and the DDC adapter | `asset` and development modules |
| Decompression | `compression`, scheduled by the consumer |
| Parsing and structured streams | [`serialization`](serialization.md), [`config`](config.md) |
| File watching | Development modules |

Defer memory mapping, unbuffered access, partial asynchronous writes and network files.

## Virtual paths

A path names a root and a location inside it, such as `engine:/shaders/sky.hlsl` or `user:/saves/slot_1.wgsave`. Each root maps to exactly one native folder. There is no search order or overlay. Patches and [user packages](../architecture.md#user-packages) need an explicit mechanism above `io`, such as the [asset manifest](../architecture.md#asset-manifest-and-loading).

| Root | Usual location | Access |
| --- | --- | --- |
| `engine` | Engine content | Read |
| `project` | Game content | Read, write in tools |
| `user` | Settings and saves | Read, write |
| `cache` | Rebuildable data and logs | Read, write |

`add_root(desc)` registers a lowercase name, an absolute native folder and an access mode. Applications define the set, with room for 64 roots. Plugins use their content namespace as the name. Tools add a root for a folder given on the command line, so native paths never spread into other modules. A missing native folder is an error, unless a writable root sets `create_if_missing`, which also creates its parent folders. Use this for `user` and `cache`, which do not exist on first launch. `remove_root(name)` requires that no file from it is open and no request refers to it. A mutex protects the table, which is read only when a path is resolved.

Validate every path in all builds. Reject missing or unknown roots, empty segments, `.` and `..`, backslashes, control characters, extra colons and names that Windows reserves, on every platform. This includes the characters `<>"|?*`, device names such as `con.txt` and segments that end in a period or space. Malformed paths and unknown roots yield `InvalidArgument`. `root:/` names the root folder itself. A valid path therefore cannot leave its root by spelling. This is not a sandbox, because symbolic links are followed.

Paths are [case-preserving UTF-8](../coding-style.md#strings-and-identity). Windows and usually macOS accept a wrong case that fails on Linux. In Debug and Development on those systems, compare the path below the root with its stored spelling when opening a file or reading its information. Return `NotFound` on a mismatch and log both spellings. Shipping skips the check. Native paths are limited to 1,024 UTF-8 bytes in a stack buffer. Longer ones fail with `OutOfCapacity`.

## Files and blocking operations

`FileSystem` keeps open files in a fixed pool of 256 by default and returns a `FileHandle`. These files are opened for reading only. All reads take an explicit offset, so there is no shared cursor and one file can serve many threads.

| Operation | Contract |
| --- | --- |
| `open(path)`, `close(file)` | Closing with outstanding requests is a programming error, enforced in every build |
| `get_size(file)` | Size when opened |
| `read(file, offset, destination)` | Fill the whole destination or fail |
| `get_info(path)` | Type, size and modification time. `NotFound` is an ordinary result |
| `write_file(path, data, durability)` | [Replace the whole file safely](#safe-writes) |
| `open_writer(path, mode)` | Return `Result<FileWriter>` for a [file that grows](#growing-files) |
| `enumerate(path, visitor)` | Visit one folder. Order is unspecified, so tools sort for deterministic output |
| `create_directories`, `rename`, `remove_file`, `remove_directory` | Only empty folders can be removed |

These calls block. Use them during startup and on dedicated threads, never in frame work. Background tasks may use them only where the application [allows it](jobs.md#workers-and-scheduling), as tools and the editor do for cooking. Games keep the ban, because a slow disk could occupy their few background workers. Development builds flag violations through the [execution context](memory.md#tracking-and-bootstrap).

## Asynchronous requests

```cpp
const io::ReadDesc desc{
    .file        = package,
    .offset      = entry.offset,
    .destination = staging.as_span(),
    .priority    = io::Priority::Normal,
    .queue       = &m_completions,
    .user_data   = asset_index,
};
WG_TRY(m_async_io.submit(desc));

// Later, at a safe point.
std::array<io::Completion, 32> completions;
const usize count = m_completions.poll(completions);
```

`AsyncIo` accepts three operations.

| Operation | Result |
| --- | --- |
| `ReadDesc` | Fills the destination completely or fails. Keep long-lived packages open and read ranges from them |
| `OpenDesc` | Opens a path on an IO thread and returns the handle and size. Use for loose development files |
| `WriteFileDesc` | Replaces a whole file safely |

**Submission.** Requests live in a fixed pool of 4,096 by default. `submit` accepts one descriptor or a batch, optionally returns `IoRequestHandle` values and never blocks on disk. It reserves a request slot and a place in the completion queue. If either is unavailable, it returns `OutOfCapacity` and submits nothing from the batch. Malformed descriptors reject the batch with `InvalidArgument`. All requests of a batch use one completion queue. Each slot stores a path of up to 1,024 bytes, so the default pool takes about 5 MiB. Any thread may submit.

**Memory.** Callers provide all buffers and paths. Copy the path at submission. The destination or source belongs to `io` until the completion is polled. Do not read, move or free it earlier, even after cancelling.

**Completion.** Every accepted request produces exactly one `Completion` with the handle, status, byte count, `user_data` and any opened file. Because space was reserved, publishing never blocks or loses results. Order can differ from submission. The request slot and its use of the file are released just before publishing, and the request handle becomes stale.

Each consumer owns a `CompletionQueue` with a fixed capacity and polls it from one thread at a time. When the queue is full, the consumer keeps its own backlog and submits again after polling. This makes each system bound its outstanding work. Tools can call `wait(timeout)`. An optional notification function runs on the IO thread after publishing and receives a copy of the completion. It can signal an [external completion node](jobs.md#execution), using `user_data` to find the token. It must be short and must not block, submit or poll.

**Cancellation.** `cancel(handle)` is a request. Queued work completes as `Cancelled`. A read in progress stops at its next chunk boundary or finishes normally. A file replacement that has started runs to its end. In all cases wait for the completion before reusing memory. Because a request can complete at any moment, `cancel` and `set_priority` ignore stale handles. `set_priority(handle, priority)` affects chunks that have not started.

## Scheduling

Dedicated [Platform threads](platform.md#threads) perform blocking operations. Four threads with 256 KiB stacks are the default and two are the minimum. They are independent of job workers, so a slow disk cannot stall frame work.

- Split reads into chunks of at most 1 MiB. Threads choose the next chunk by priority, then submission order. An urgent read therefore waits for one chunk rather than a whole file.
- Priorities are `High` for audio and imminent needs, `Normal` for streaming and `Low` for prefetching. `Low` can occupy at most half the threads. After 16 consecutive higher-priority chunks, serve one waiting lower-priority chunk to prevent starvation.
- An optional byte rate limits `Normal` and `Low` together. `High` ignores the limit but consumes from it, up to a debt of a tenth of a second so that a burst cannot block the rest for long.
- Replace files with the same path one at a time in submission order, regardless of priority, so an older save can never overwrite a newer one. Paths that differ only in ASCII case count as the same. Different files can proceed in parallel.
- File replacement may occupy all threads but one, so a slow flush cannot block every read.

One mutex protects the queues, held only to take or publish work and never during a disk operation. Requests are large enough that contention should not matter. Measure before replacing it.

**Native reads.** Use `pread` on Linux and macOS. On Windows, open files with `FILE_FLAG_OVERLAPPED` and give each thread its own event to wait on. Ordinary synchronous handles serialize all reads of one file, which would defeat multiple threads on a package. Reading a cached 256 MiB file in 1 MiB pieces on Windows 11, one overlapped handle grew from 5.6 GiB/s with one thread to 13.2 GiB/s with four. A synchronous handle stayed at 6 GiB/s. Retry interrupted and partial reads. Use the OS file cache. Use extended-length paths on Windows.

A native queue such as IOCP or io_uring can replace the threads behind the same API if measurements show that thread count limits throughput.

## Safe writes

Blocking and asynchronous writes share one sequence. The caller selects a `Durability`.

1. Create missing folders below the root, then write a uniquely named temporary file in the destination folder.
2. For `Durable`, flush its contents to the device. Close it.
3. Atomically rename it over the destination. For `Durable`, flush the folder and the parents of newly created folders where the OS supports it.

| Durability | Use | Guarantee |
| --- | --- | --- |
| `Durable` (default) | Saves, settings and authored files | The complete old or new contents survive a process crash and power loss, as far as the file system and device honor flushes |
| `Rebuildable` | Derived data such as DDC entries | The same after a process crash. Power loss can leave missing or damaged contents, so readers must validate them with a checksum and rebuild |

On failure, remove the temporary file and leave the original untouched. If only the final folder flush fails, the new contents are already in place but may not survive power loss. Temporary names are `.wmoge-<process>-<number>.tmp`. A crash can leave a stray one, which its owner may delete later.

Readers that have the old file open keep reading its old contents. On Windows this needs a rename with POSIX semantics. Fall back to `MoveFileExW` where a file system lacks it, which fails while the file is open. Retry for about a quarter second when another program, such as a virus scanner, holds the file.

Ordering covers asynchronous requests to one path within a process. Do not mix them with blocking writes to the same file. The root must be writable. The source buffer must stay unchanged until completion, so take a snapshot of live game state first. This protects against interrupted writes only. Save formats need their own versioning and checksums.

## Growing files

`FileWriter` writes a file piece by piece, for logs and for tool output too large for memory. It is a move-only, blocking object that follows the [blocking rules](#files-and-blocking-operations) above.

- `open_writer` creates or truncates the file in `Create` mode and continues at its end in `Append` mode. Both create missing folders below the root, which must be writable. Each writer occupies one slot of the file pool.
- `write(data)` writes everything or fails. `flush()` forces data to the device. `close()` returns the final status. Destruction closes the file and logs a failure.
- Only one writer may use a path at a time. Never combine it with file replacement on the same path.

An interruption can leave a partial file. Tools therefore write a package under a temporary name, flush it, close it and rename it when complete. Log sinks accept a cut-off last line. A sink that writes to a file must run on a thread that may block.

## Failures and lifetime

Return `NotFound`, `AccessDenied`, `EndOfData`, `DiskFull`, `Cancelled` or a general device failure. Absence and cancellation are not logged. Log other failures once with the virtual path and native error. Never retry failed reads automatically, except for interruptions.

`AsyncIo` depends on `FileSystem`. Both preallocate during `initialize` and allocate nothing afterwards.

**The application creates `FileSystem` during bootstrap**, because it reads project descriptors, plugin definitions and [settings](config.md#startup) before DI builds services. It binds the object with `to_instance` and shuts it down after the service container. Small programs without this need can let `register_services` create it. `io` provides both registrations.

Consumers shut down first, following [DI order](di.md#lifecycle). Each cancels its requests with `cancel_all(queue)` and drains its queue before destroying it. `io::drain(queue, file_system)` wraps the Core operation, discards the results and closes any file whose open completed unclaimed. A consumer that polls a cancelled open must still check for a returned file and close it. Destroying a queue without draining it can be [fatal](core.md#completion-queues). `AsyncIo` then rejects new work, finishes active operations and joins its threads.

Report queue depth, latency per priority, bytes read and thread utilization through [Core profiling](core.md#profiling).

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Dedicated IO threads behind an asynchronous API | One portable implementation with simple cancellation. Each active operation occupies a thread | Native queues reach greater depth with fewer threads but need separate code per OS, and io_uring is often disabled |
| `FileSystem` can exist before DI | Startup files use the same paths and errors as all others. The application owns its lifetime | A separate bootstrap reader would duplicate the API |
| Named roots without overlay | A path has one meaning and needs no search | Layered folders ease overrides but make results depend on mount order. Native paths expose install locations |
| Asynchronous whole-file replacement | Saves neither stall frames nor end up half written | Blocking saves can stall. General asynchronous writes leave partial files and ordering to callers |
| Explicit reads without mapping | Disk access is scheduled, budgeted and returns errors | Mapping saves copies but can stall any thread and turns disk errors into crashes |
| Completion queues with reserved space | Completions are never lost and never block IO threads. Consumers must size their queues | Callbacks run consumer code on IO threads. Polling individual requests scales poorly |
| Caller-provided buffers | Reads go directly to their destination and memory stays in the consumer's budget | Buffers from `io` would add copies and hidden ownership |
| Blocking `FileWriter` for growing files | Covers logs and large packages with little code. Interrupted writes can leave partial files | An asynchronous writer needs ordering and failure rules without a current consumer. Whole-file writes limit packages to available memory |
| Blocking calls in background tasks only in tools | Importers and cooking can read files directly, while game workers never wait for a disk | Allowing them everywhere can stall decompression. Forbidding them everywhere conflicts with libraries that read files themselves |
| Writes create missing folders | First saves and cache files need no preparation. A mistyped path creates a stray folder | Requiring existing folders forces blocking calls at startup. A flag per write is easy to forget |
| Priorities with chunked reads | Urgent reads wait for one chunk at most when all threads are busy | A reserved thread responds faster but is mostly idle. A single queue lets large loads delay audio |
| Ordering per path, optional flush | The last submitted save wins, while cache writes run in parallel without flushing. Cache readers must validate | Always flushing makes cooking many small files slow. A single global order also blocks unrelated files |
| Case check in development builds | Finds portability mistakes on the main development platform at a small cost per open | Requiring lowercase breaks original source names. Checking only in tools misses paths in code |

## References

- [Synchronous and asynchronous IO on Windows](https://learn.microsoft.com/en-us/windows/win32/fileio/synchronous-and-asynchronous-i-o)
- [`pread`](https://man7.org/linux/man-pages/man2/pread.2.html)
- [`rename`](https://man7.org/linux/man-pages/man2/rename.2.html)
