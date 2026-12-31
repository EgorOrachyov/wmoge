# Platform

[Architecture](../architecture.md#runtime-layers) · [Core](core.md) · [DI](di.md) · [Dependency audit](../dependencies.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`platform` is one L1 runtime module under `engine/code/runtime/platform/` and depends on `core` and `di`. It wraps operating system facilities for Windows, Linux and macOS. Public headers live under `include/wmoge/platform/` and use namespace `wmoge::platform`. They never include OS or GLFW headers.

| Header | Responsibility |
| --- | --- |
| `clock.hpp` | Time types, waiting |
| `thread.hpp` | Native threads and thread identity |
| `system_info.hpp` | Processor and memory description |
| `system_paths.hpp` | Known folders |
| `command_line.hpp` | UTF-8 process arguments |
| `dynamic_library.hpp` | Shared library loading |
| `crash_handler.hpp` | Reports for native faults |
| `unicode.hpp` | Bounded UTF-8 and UTF-16 conversion for native calls |
| `window.hpp`, `event.hpp`, `window_system.hpp` | Windows, monitors, cursors and events |
| `platform_services.hpp` | [Service declaration and registration](di.md#module-integration) |

`WindowSystem` is the only service. Everything else consists of values and free functions that work before composition and in every application.

| Concern | Owner |
| --- | --- |
| File access, directories, mounts and async IO | `io` |
| File watching | Development modules |
| Worker threads and scheduling | `jobs` |
| Device state, dead zones, actions and mapping | [`input`](input.md) |
| Surfaces, swapchains and presentation | [`rhi`](rhi.md#presentation) and its graphics plugins |
| Argument parsing, entry points and the main loop | `app` or the application |
| Native heap, virtual memory, debugger and fatal output | [Core](core.md), privately |

Defer clipboard, input method composition, native dialogs, process launching, exclusive fullscreen and minidumps until a consumer needs them. **Vibration of gamepads needs a patch of GLFW**, which has no function for it. [`input`](input.md#vibration) declares the API without effect.

## Implementation layout

Select sources through CMake. Keep shared POSIX code in `src/posix/`, OS code in `src/windows/`, `src/linux/` and `src/macos/`, and the window backend in `src/glfw/`. A future console or mobile port replaces the affected folders behind the same headers.

## Time

`Clock` aliases `std::chrono::steady_clock`, `Duration` is a nanosecond duration and `TimePoint` is the matching time point. Provide `to_seconds(Duration)` returning `f64`. Use `std::chrono::system_clock` only for dates in diagnostics and files.

Keep absolute time as `TimePoint` and convert only differences to floating point. [`app`](app.md#frame-clock) measures real frame time. [`runtime` and `world`](../architecture.md#runtime-pipeline) derive application and simulation time from it.

`sleep_until(time)` waits at least until the given time, using a high-resolution timer where the OS offers one. Use it for frame pacing. Never use it for synchronization or inside jobs.

## Threads

```cpp
platform::Thread thread;
WG_TRY(thread.start({
    .name       = "worker 0",
    .stack_size = 512 * 1024,
    .priority   = platform::ThreadPriority::Normal,
    .function   = &run_worker,
    .context    = &worker,
}));

// Signal the worker to stop first.
thread.join();
```

`Thread` owns one native thread and is non-copyable and non-movable. Standard threads cannot set a stack size, so use native creation.

- `function` is a plain function pointer taking `void*`. The context must live until `join` returns.
- `start` returns a failure if the OS refuses. Round the stack size up to native limits. Zero selects 1 MiB on every platform.
- `join` waits for completion. Destroying a `Thread` that has not been joined is fatal in every build, because joining implicitly could hang without explanation. Code that can return early after `start` must first signal and join. There is no detach or forced termination.
- Priorities are `Low`, `Normal`, `High` and `Realtime`, the last for dedicated audio. They are requests. If the OS denies one, the thread runs normally and a warning is logged once.
- Apply the name to the OS thread and the [profiler](core.md#profiling). Truncate only the OS name where the system limits it.
- Defer affinity until measurements justify it.

Only Platform creates engine threads. Third-party libraries that create their own are [accounted separately](../engineering.md#runtime-contract). Use standard synchronization primitives, so the vendored `yamc` is not needed.

`get_system_info()` returns logical, physical and performance core counts and total physical memory. Unknown counts equal the logical count. `jobs` decides how many workers to create.

## Process services

**Command line.** `CommandLine` borrows an allocator. `initialize(argc, argv)` stores UTF-8 arguments and `arguments()` returns views valid for its lifetime. On Windows, ignore `argv` and convert the native wide command line.

**Paths.** `get_known_path(folder, buffer)` writes an absolute [UTF-8 path with forward slashes](../coding-style.md#strings-and-identity) into a caller buffer and returns `Result<StringView>`. A small buffer yields `OutOfCapacity`. Folders are `Executable`, `UserData`, `UserCache` and `Temporary`. Return base folders without creating anything. `get_absolute_path(path, buffer)` resolves a path given by the user against the working directory in the same form. On Windows, `UserData` is the roaming and `UserCache` the local application data folder. The application appends its own name and creates directories through `io`. Native calls cover the executable path, so `whereami` is not needed.

**Dynamic libraries.** `DynamicLibrary::load(path)` returns a move-only owner that unloads on destruction. A default-constructed owner is empty. `keep_loaded()` gives up ownership and leaves the library loaded until the process exits. Require an absolute path and resolve dependencies only from the library's folder and system locations, never the working directory. Resolve symbols immediately and keep them local. A missing file yields `NotFound`. `find_symbol(name)` returns null if absent. [Plugins](plugin.md#lifetime) always stay loaded.

## Crash handling

`install_crash_handler()` reports faults that bypass [Core fatal handling](core.md#errors-and-emergency-diagnostics), such as invalid memory access, illegal instructions and stack overflow. Bootstrap calls it once, before starting threads. It is active in every build.

- Report the fault type, faulting address, instruction address, engine binary base and thread through Core `report_emergency`. The base recorded at installation lets symbols resolve the instruction address later. Never allocate, lock, log or run application shutdown.
- Then restore and invoke the previous handling, so the OS can still write its own report or core dump. The process always ends. Never resume execution.
- Use an unhandled exception filter on Windows and signal handlers for `SIGSEGV`, `SIGBUS`, `SIGILL` and `SIGFPE` on Linux and macOS. Leave `SIGABRT` alone because Core failures already report themselves.
- Reserve stack space for reporting stack overflow on the main thread and in every `Thread`. Other threads get best-effort reports.
- Report only the first fault. Skip installation under sanitizers, which install their own handlers. An attached debugger sees the fault first.

Defer minidumps, call stacks and upload to a separate design.

## Window system

`WindowSystem` is an abstract service implemented by a private GLFW backend. Windowed applications register it with `register_window_system(registry, desc)`.

**Headless applications leave it unregistered.** Optional consumers use [`Maybe<WindowSystem>`](di.md#registration). GLFW then never starts and no display is needed. On Linux its display libraries load only at initialization, so the same binary runs on machines without them.

All operations except `wake_events()` run on the main thread, which is the thread that calls `initialize`. Check this in every build. Only one instance can exist per process because GLFW state is global.

| Operation | Contract |
| --- | --- |
| `create_window(desc)` | Return `Result<WindowHandle>`. A missing monitor falls back to the primary one |
| `destroy_window(handle)` | Invalidate the handle at once. Its later events are discarded |
| `get_window_state(handle)` | Size, framebuffer size, content scale, focus, visibility, mode and minimized or maximized state |
| `set_title`, `set_size`, `set_mode`, `set_visible` | Request a change. The result arrives as events |
| `set_cursor_mode`, `set_cursor_shape` | `Normal`, `Hidden` or `Captured` cursor and standard shapes |
| `get_native_window(handle)` | Native identifiers for graphics backends |
| `get_gamepad_info(slot)` | Name and brand of a connected gamepad, for [icons](input.md#devices) |
| `get_monitors()` | Borrowed monitor descriptions, valid until the next pump |
| `get_key_name(key, buffer)` | Name under the current keyboard layout, for binding menus |
| `pump_events()`, `wait_events(timeout)` | Return `Span<const Event>` |
| `wake_events()` | End a wait from any thread |

`WindowDesc` holds the title, size, mode, monitor, visibility and resizing flags. Modes are `Windowed` and `BorderlessFullscreen`. Support several windows from the start through a `FixedPool` of 16, enough for the editor and previews. A close request only produces an event, and the application decides whether to destroy the window.

**Sizes.** Window size uses the desktop's logical units. Framebuffer size uses pixels and determines the swapchain extent. They can differ, so never derive one from the other. A minimized window can report a zero framebuffer, in which case rendering skips it.

**Graphics.** `NativeWindow` contains a kind (`Win32`, `X11`, `Wayland`, `Cocoa`), a display pointer and a 64-bit window value. The application copies these values into the [RHI surface description](rhi.md#presentation) and destroys the swapchain before the window. Neither `rhi` nor graphics plugins depend on Platform.

## Events

One pump gathers everything that arrived since the last and returns it in order. The span and any text it references stay valid until the next pump or wait. Consumers iterate it. There are no subscriptions.

```cpp
for (const platform::Event& event : window_system.pump_events()) {
    if (event.type == platform::EventType::WindowCloseRequested) {
        is_running = false;
    }
}
```

`Event` is a trivially copyable tagged record with a type, window, receipt time and payload. Read only the payload that matches the type.

| Group | Events |
| --- | --- |
| Window | Close requested, resized, framebuffer resized, scale changed, focus gained or lost, minimized, maximized, restored, monitors changed |
| Keyboard | Key pressed, repeated or released with modifiers. Text entered as a Unicode code point |
| Mouse | Moved, raw motion, button pressed or released, wheel, entered or left |
| Gamepad | Connected, disconnected, button changed, axis changed |
| Other | File dropped, one event per path. Events lost |

- **Keys and text are separate.** `Key` names a physical position using US layout names, so WASD works on every layout. Use text events for typing.
- **Focus loss** produces a focus event followed by releases for all held keys and mouse buttons.
- **Raw motion** is reported while the cursor is captured and the OS supports it. Otherwise use ordinary movement.
- **Gamepads** are polled once per pump and compared with the previous state. Their events follow all others. Presses shorter than one pump interval can be missed. Values are unfiltered. Sticks range from -1 to 1 and triggers from 0 to 1.

**Capacity.** Preallocate 1,024 events and 64 KiB of text by default. In the last quarter of the capacity, merge new mouse movement only if the last queued event is movement of the same kind in the same window. Keep the newest position and sum relative motion. Movement never crosses another event, so clicks keep their position. If the queue still fills, drop further events and end the pump with one `EventsLost` event in a reserved slot. `input` then resets its device state so no key stays stuck. Connected gamepads report their connection and state again in the next pump.

Callbacks can also arrive between pumps, for example while creating a window. Collect them in a second buffer of the same size so the returned span stays valid.

**Recording.** The ordered stream is the only input source, so a recorded sequence can replay a session. Recording must copy referenced text.

**Windows resizing.** While the user drags or resizes a window, Windows holds the main thread inside the pump and frames pause. The runtime's catch-up limit absorbs the long frame. Revisit with a separate render thread if it becomes a problem.

## GLFW integration

Link the vendored GLFW statically and privately into the engine binary. Only `src/glfw/` includes it. Disable its examples, tests, documentation and install rules, and enable both X11 and Wayland on Linux. Preserve its license in distributions.

Route its allocations through an adapter over the injected allocator. WMOGE allocators have no reallocation, so the adapter stores each block's size in a small aligned prefix and allocates, copies and frees when GLFW asks to grow. GLFW does not check for exhaustion, so treat its allocations as required. Budget it under its own [memory domain](memory.md#domains-and-budgets). Some GLFW event paths allocate, for example for dropped files. Measure them and exempt this domain from steady-state allocation checks. Memory allocated by the OS and display libraries is not tracked.

Translate GLFW errors to one `Status` and one log message. Callbacks only append to the event queue.

## Lifetime and failures

The `WindowSystem` constructor binds its allocator. `initialize` starts GLFW and preallocates the queue. It fails cleanly without a display. `shutdown` requires swapchains to be gone, destroys remaining windows with a warning and stops GLFW.

Return `SystemError` for refused OS operations, such as window creation, thread creation or library loading, and log the native error once. Treat stale handles, calls from the wrong thread and unjoined threads as programming errors, enforced in every build.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| GLFW behind `WindowSystem` | Small, vendored and supports custom allocation. Lacks rumble and full input method support, and future ports need another backend | SDL3 covers more devices but is a large new dependency overlapping other modules. Native code means several implementations before the first window |
| One ordered event stream | Keeps order, short key presses and text, and is easy to record. Consumers must track state | State snapshots lose short presses. Callbacks run at hard-to-predict points |
| `io` owns all file access | One owner for file handles, errors and budgets | Blocking files in Platform would duplicate the API |
| Headless means no `WindowSystem` | No fake behavior or display requirement. Consumers handle absence explicitly | A null backend hides missing windows. A hidden window fails without a display |
| Native `Thread`, fatal if not joined | Explicit stack sizes, priorities and names. A missing join fails at once | `std::thread` offers none of these portably. Automatic joining can hang. A built-in stop flag cannot wake blocked threads |
| Fixed event queue with merging and `EventsLost` | No allocation during frames and a defined recovery. Extreme bursts lose events | Always merging movement loses detail. A growing queue allocates during frames |
| Basic crash report | Native crashes leave a trace on every OS at low cost. Needs one public Core function | Deferring leaves silent crashes. Minidumps need tooling and symbol handling per OS |
| Borderless fullscreen only | Simple switching and reliable multi-monitor use. Render scaling covers lower resolutions | Exclusive mode can change resolution and refresh rate but adds mode handling, ties into the graphics API and has no Wayland equivalent |
| Free functions outside `WindowSystem` | Available during bootstrap without registration | Services for clocks or paths add injection without interchangeable implementations |

## References

- [GLFW input guide](https://www.glfw.org/docs/latest/input_guide.html)
- [GLFW window guide](https://www.glfw.org/docs/latest/window_guide.html)
- [High-resolution waitable timers](https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw)
