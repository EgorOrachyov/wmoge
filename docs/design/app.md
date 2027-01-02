# Application

[Architecture](../architecture.md#application-composition) · [Dependency injection](di.md) · [Plugins](plugin.md) · [Configuration](config.md) · [Platform](platform.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`app` is one small L4 runtime module under `engine/code/runtime/app/`. It starts a program in a fixed order, runs its loop and shuts it down. It depends on `core`, `di`, `platform`, `io`, `plugin`, `schema`, `serialization` and `config`. Public headers live under `include/wmoge/app/` and use namespace `wmoge::app`.

| Header | Type | Responsibility |
| --- | --- | --- |
| `application.hpp` | `Application`, `ApplicationDesc`, `run` | What a program implements and how it starts |
| `application_context.hpp` | `ApplicationContext` | Access to bootstrap objects and exit requests |
| `project.hpp` | `ProjectInfo`, `ProjectLoader`, `CookedProjectLoader` | Project name and plugins |
| `frame_clock.hpp` | `FrameClock` | Frame time and frame limit |
| `app_services.hpp` | Service identities | Lets services depend on the context and project |

`app` does not know `runtime`, `rhi` or `input`. Programs that need them combine them in their own `Application`. The same startup therefore serves games, the editor, samples, headless runs and command-line tools.

| Concern | Owner |
| --- | --- |
| Frame graph, worlds and simulation time | `runtime`, `world` |
| Windows and raw events | [`platform`](platform.md#window-system) |
| Reading `.wgame` and `.wgplugin` as YAML | Development module `project` |
| Save games | [`save`](save.md) and the game |
| Document recovery | Editor |

## Application interface

```cpp
class Application {
public:
    virtual ~Application() = default;

    virtual Status register_types(schema::TypeRegistry& types) = 0;
    virtual Status register_services(ApplicationContext& context, di::ServiceRegistry& services) = 0;
    virtual Status start(ApplicationContext& context, di::ServiceContainer& services) = 0;
    virtual Result<Step> step() = 0;
    virtual void   save_critical_data(Status reason) {}
    virtual void   stop() = 0;
};

int main(int argc, char** argv) {
    TriangleSample sample;
    return app::run(sample, {.name = "triangle"}, argc, argv);
}
```

| Function | Purpose |
| --- | --- |
| `register_types` | Add the schema types of the modules in use |
| `register_services` | Add their services and declare the [roots](di.md#registration) that `start` needs |
| `start` | Create windows, swapchains and worlds |
| `step` | Run one frame and return `Continue` or `Exit`. A tool does all its work in the first call |
| `save_critical_data` | Save what must not be lost after a [serious error](#serious-errors) |
| `stop` | Finish running work, wait for the GPU, then release everything created by `start` |

All functions run on the main thread. The launcher, editor, tools and samples implement this interface directly. There are no engine base classes for these kinds of programs. Share code between them through ordinary helpers.

`ApplicationContext` gives access to the allocator, file system, settings, command line and project. It also offers `request_exit()`. The host lends these objects and the type registry to DI as well, so services receive them as ordinary dependencies. It also registers [`AsyncIo`](io.md) and [`SettingsStore`](config.md#changing-settings), which DI creates only if something needs them.

## Startup

| Step | Work |
| --- | --- |
| 1. Foundation | Memory tracking, crash handler, command line, console log |
| 2. Files | Create the [`FileSystem`](io.md#failures-and-lifetime), add the `engine` and `project` roots |
| 3. Project | Load the project description |
| 4. User folders | Add the `user` and `cache` roots, open the log file |
| 5. Plugins | [Resolve, load and check](plugin.md#startup) |
| 6. Types | Register types of the application, then of plugins |
| 7. Settings | [Apply all layers](config.md#layers) |
| 8. Services | Register services of the application, then of plugins. Construct and initialize them |
| 9. Start | Call `start` |

In step 6, a program that cooks also lends its [asset registries](asset.md#extensions) to the plugins. `Application` gets a function for this together with the first such program, the launcher or the editor.

The `engine` root is the folder of the executable, where the build places [compiled shaders](shaders.md), plugins and the [standard files of the runtime](runtime.md#files).

The user folders come after the project, because they contain its name, such as `<UserData>/Night Shift/`. The name must therefore be a valid file name on every platform. `ApplicationDesc::user_folder` replaces the folders of the OS, for example in tests. The log file is written to `cache:/logs/`.

**If a step fails, undo only the steps already begun**, in reverse order, and return exit code 1. `stop` runs if `start` was called, even if it failed, so it must accept a partly completed start. The first error is kept and logged.

### Project

The project folder comes from `--project <folder>`, or is the folder of the executable. Relative folders start at the working directory. `ProjectInfo` holds the name, selected plugins and all available plugins with paths and dependencies. Library paths may be relative to the folder of the executable, like those of the [generated table](plugin.md#plugin-definition).

**The runtime has no YAML parser**, so the executable supplies a `ProjectLoader`.

| Program | Loader |
| --- | --- |
| Launcher and editor in Debug and Development | `project::YamlProjectLoader` reads the `.wgame` file and all `.wgplugin` files below `engine:/plugins/`. Static builds use the plugins of the static table. The loader adds [development parts](plugin.md#development-parts) |
| Launcher in Shipping | `CookedProjectLoader` reads the [cooked](serialization.md#cooked-files) project from `project:/project.wgcooked`. Plugins and their dependencies come from the [static table](plugin.md#plugin-definition) |
| Samples and small tools | None. They fill `ProjectInfo` in C++ |

```yaml
type: wmoge.app.ProjectDesc
version: 1
data:
  name: Night Shift
  plugins: [rhi_vulkan, encounters]   # Dependencies are added automatically
  renderers: [deferred]               # Cooking compiles materials only for these. All if empty
```

`app` owns this schema, because Shipping reads the cooked form. The tool `wmoge_project_cooker` converts the file, together with the [frame and system lists](runtime.md#files) and the [actions of the player](input.md#files), and leaves out plugins that exist [only for development](plugin.md#development-parts). The [options sample](../development.md#projects) shows both ways.

Changing the project or its plugins restarts the program.

### Logging

A log thread flushes the [Core queue](core.md#formatting-and-logging) about every 50 ms and writes to the console and log file. Main and worker threads therefore never wait for the disk. Keep messages in a 64 KiB buffer until the file is open. File names contain the program and its start time in UTC. Keep the logs of the last five runs of a program. If the file cannot be opened, continue with the console. Report messages that a full buffer or queue lost.

## Frame loop

`app::run` calls `step` until it returns `Exit`, an error occurs or an exit was requested. A game or editor frame has this shape:

```cpp
Result<app::Step> GameLauncher::step() {
    const app::FrameTime time = m_frame_clock.begin_frame();

    for (const platform::Event& event : m_window_system->pump_events()) {
        handle_window_event(event);
        m_input->process(event, m_ui->process(event)); // The UI can consume events
    }
    m_input->update(time.elapsed, platform::Clock::now());
    simulation::set_input(m_world, *m_input);

    WG_TRY(m_runtime->execute_frame(time.elapsed));
    if (m_device->is_lost()) {
        return StatusCode::DeviceLost;
    }

    return m_close_confirmed ? app::Step::Exit : app::Step::Continue;
}
```

- **Handle events before the frame graph.** [`runtime`](runtime.md) cannot depend on `platform`, and window calls belong to the main thread.
- A minimized game waits up to 100 ms for events instead of pumping, so it uses little power. Simulation and audio follow the rules of the game.
- The [input design](input.md#frame) explains the order of debug UI, UI, input and worlds.
- Headless programs skip events and input.

### Frame clock

`FrameClock` measures the real time between frames. [`runtime`](runtime.md#time) derives the steps of each world from it.

- `begin_frame` waits until the next frame is due, then returns the frame number and elapsed time.
- Limit the elapsed time to 100 ms. A breakpoint, a loading pause or a dragged window then causes no large jump.
- `app.frame_limit` is a player [setting](config.md) in frames per second. Zero means no limit. Vertical sync is a separate option of the renderer.

## Serious errors

An error returned by `step` ends the program. **[Device loss](rhi.md#device-loss) is one of these errors** and needs no special path.

1. The loop stops. No further frame starts.
2. `app` logs the error and calls `save_critical_data(reason)` once.
3. Normal shutdown follows, with exit code 1.

- The function decides what to save. A game calls its save system, and the editor writes recovery copies of open documents, never over the originals.
- Services, worlds and other CPU data still work. **Do not call the RHI.** Use blocking [durable writes](io.md#safe-writes), because no frame can stall anymore.
- Handle errors inside the function. A failed save never prevents shutdown.
- Do not call it when startup fails, because nothing worth saving exists yet.
- Nothing is saved after a crash or a fatal check. Memory may be damaged, and the process ends at once.

Return errors from `step` only if the program cannot continue. A missing asset or a failed script is handled where it happens.

## Exit

`request_exit()` works from any thread and takes effect after the current step. A click on the close button only produces an [event](platform.md#window-system), so the program can first ask whether to save.

1. Finish the current step.
2. Call `stop`.
3. Shut down services in reverse order, then destroy them.
4. Write the remaining messages, close the log file and shut down the file system. The console stays available.
5. Stop the log thread, report leaks and end memory tracking.

Plugin libraries [stay loaded](plugin.md#lifetime). The exit code is 0 for success and 1 for any error. Tools report details in the log.

## Deferred

- **Error window.** If startup fails in a windowed game, the message appears only in the log. Add a system message box to `platform` later.
- **Interrupt signals** such as Ctrl+C in long-running tools.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| One interface for all programs | Little to learn, and startup is identical everywhere. Programs repeat a few lines | Base classes for games, editor and tools add layers and pull higher modules into `app` |
| Program owns the frame | `app` stays independent of `runtime`, and samples work without it | A fixed frame in `app` needs options for every kind of program |
| Fixed startup order | Each step can rely on the earlier ones. Unusual programs cannot reorder it | Configurable phases are flexible but hard to reason about |
| Loader passed in by the executable | No YAML in the runtime and one startup path | A parser in the runtime ships unused code. Always cooking first slows down daily work |
| Events before the frame graph | Keeps `runtime` free of `platform`. Input is as fresh as the start of the frame | A graph node for events needs a dependency or an adapter |
| One save function | Clear order, no registration and one place to look. The program must know its save system | Registered handlers reach unknown systems but need rules for order and lifetime. Add them later if a save system needs them |
| Every step error ends the program | One path for device loss and all other errors | Recovery per error type is complex and rarely tested |
| Log thread | File writes never delay a frame. A crash can lose the last messages, which emergency output covers in part | Flushing in the main loop can stall and stops during long steps |
