# Development

[Engineering handbook](engineering.md) · [C++ style](coding-style.md) · [Contributing](../CONTRIBUTING.md)

These are the approved build and automation conventions for the rewrite. See the [build system design](design/build-system.md) for target composition, generation and SDK contracts. Introduce presets and workflows incrementally as their targets become available.

## Build

Use CMake 3.28 or newer and C++20 with language extensions disabled. Disable exceptions and native RTTI for first-party C++. Enable strict warnings and treat them as errors. Keep third-party code outside first-party quality policies.

| Platform | Supported compilers | Hosted CI |
| --- | --- | --- |
| Windows | MSVC, optional clang-cl | MSVC x64 |
| Linux | Clang, GCC | Clang x64 |
| macOS | AppleClang | AppleClang ARM64 |

Target little-endian x64 and ARM64. See [Core configuration defaults](design/core.md#configuration-defaults) for the diagnostic policy. The [generated configuration template](../cmake/config.hpp.in) shows which settings the current build supplies. Prefer Ninja and support Visual Studio and Xcode generators. Share presets in `CMakePresets.json`. Keep local overrides in Git-ignored `CMakeUserPresets.json` and outputs in `build/<preset>/`.

GLFW needs a C compiler and, on Linux, the X11 development packages (`libx11`, `libxrandr`, `libxinerama`, `libxcursor`, `libxi`, `libxkbcommon`) and the Wayland ones (`libwayland`, `wayland-protocols`, `wayland-scanner`, `pkg-config`). A static SDK also needs CMake to find the system thread library.

Running the Vulkan backend needs a driver that meets the [hardware requirements](design/rhi.md#hardware-requirements). Building it needs no Vulkan SDK. Install the SDK or the Vulkan validation layers separately to check API use in Debug and Development.

**Compiling shaders needs the Vulkan SDK**, which contains a DXC that produces SPIR-V. The DXC of the Windows SDK cannot. Generated C++ and HLSL files are committed, so changes to C++ code alone do not need it. See the [shader toolchain](design/shaders.md#compilation).

Run `cmake --list-presets` from a shell with the compiler and Ninja on PATH. On Windows use an x64 developer shell. For example, build and install the minimal linkage sample with

```sh
cmake --preset windows-msvc-x64-development
cmake --build --preset windows-msvc-x64-development
cmake --install build/windows-msvc-x64-development
```

Run `bin/wmoge_sample_build` under the preset directory. It checks the linked LZ4 version through the engine API. With [CPU profiling](#cpu-profiling) enabled, the sample also exercises the five Core profiling macros across the executable and engine boundary. Link `wmoge::engine` for the public [Core dependencies](dependencies.md#core-integrations), including `fmt` and `unordered_dense`. MSVC targets using the engine’s no-unwind policy also set `_HAS_EXCEPTIONS=0` for the standard library. The build leaves the legacy `deps/CMakeLists.txt` inactive.

Run `bin/wmoge_sample_windows` to open three windows and print their events. Close them all to exit.

Run `bin/wmoge_sample_triangle` to draw a triangle with the Vulkan backend. Build the target `wmoge_shaders` first. In Debug and Development, F1 opens the [debug UI](design/debug-ui.md#input). Move the camera with WASD, Q, E and the mouse, or with the sticks and triggers of a gamepad. Shift or pressing the left stick is faster. Escape, Start or closing the window exits.

Run `bin/wmoge_sample_render` to draw a field of spheres with the [renderer](design/render.md). Some of them move, disappear and return in every frame. It also needs `wmoge_shaders`. `--frames` ends it after as many frames. With `--project samples/render` it cooks and adds an imported model with several instances of one [material](design/render-materials.md#graph). The model gains detail when the camera comes closer. `--package FOLDER` takes the model from a package:

```sh
wmoge_asset_tool package samples/render game.wgroots package
wmoge_sample_render --package package
```

The first start with a package [creates all pipelines](design/render-materials.md#pipelines-at-the-start-of-the-game). The sample keeps the cache of the driver in the folder `wmoge_sample_render` of the user's cache folder. Delete it to repeat a cold start.

`wmoge_render_image_tests` renders small images on the real GPU, checks their pixels and fails on any validation message. Without a suitable GPU or compiled engine shaders, it skips itself. It saves its images if the working directory contains a folder `test_images`.

`wmoge_rhi_vulkan_tests` runs on the real GPU without a window and fails on any validation message. It skips itself on machines without a suitable GPU. Its shaders are compiled by hand with the command in the `.hlsl` file and committed as `.generated.hpp`.

### Schema generation

List a module's `.wgschema` files in `SCHEMAS`. Use the [schema language](design/schema.md#language). Import files of the same module in quotes, relative to the importing file, and files of [other modules](design/schema.md#imports) as `<module/path.wgschema>`. See the [fixture](../engine/dev/schema_tools/schemas/sample.wgschema).

```sh
cmake --build --preset windows-msvc-x64-development --target wmoge_generate
cmake --build --preset windows-msvc-x64-development --target wmoge_check_generated
```

A module can import from its `PUBLIC_DEPS`, a plugin from its `MODULE_DEPS` and `PUBLIC_PLUGIN_DEPS`. Programs and tests that call `wmoge_schema_inputs` list the modules after `DEPS`. For the first generation of a new schema, run the compiler directly, because CMake needs the listed files to exist.

Commit the module's `generated/` directory with its inputs. Ordinary builds consume tracked files. The check target compares them without rewriting them and runs in default CI builds. For direct use, run `wmoge_schema_compiler MODULE OUTPUT INPUT... [--check]`. Add `--import MODULE=SCHEMAS` for each module that the inputs import from, `--indirect MODULE=SCHEMAS` for modules behind those, and `--export MACRO=HEADER` for plugins. The output directory is normally `generated/`. Set `WG_HOST_TOOLS_DIR` to the directory containing the host executable when cross-compiling.

List every file of the module, including imported ones. For example, `schemas/render/types.wgschema` in module `graphics` produces these files under `generated/`.

| File | Purpose |
| --- | --- |
| `include/wmoge/graphics/render/types.generated.hpp` | Runtime types and layout checks |
| `include/wmoge/graphics/render/types_source.generated.hpp` | Editable types and descriptions for development builds |
| `src/render/types.generated.cpp` | Loading and settings tables for this file |

Imports generate matching includes in both headers. Keep imports acyclic. The runtime module helper compiles each generated source and one `src/registration.generated.cpp`. Call `wmoge::schema::register_graphics(registry)` once during startup and freeze the registry after all modules register. The module-wide `registration.names` tracks renames. Remove obsolete outputs when renaming or deleting schemas. The check target reports stale, missing and extra files.

For [assets](design/schema.md#assets), open the generated description with `schema::open_block<TextureDesc>`. Keep `Texture` available for the runtime class. The editable header provides `TextureSource` as an alias of `TextureDesc` when their layouts are identical, and the description through `schema_tools::description_of<TextureSource>()`. A reference stores a typed UUID in the editor and exposes `Handle<Texture>` through `handle()` after loading.

For VS Code highlighting, copy [the extension directory](../tools/schema_compiler/vscode) to your local extensions folder and reload VS Code.

### Shader compilation

List the [declarations](design/shaders.md#shader-files) of a shader library with `wmoge_add_shaders`, including the ones they include. Code generation uses the same targets as schemas and needs no Vulkan SDK. Commit its results.

```cmake
wmoge_add_shaders(triangle DIRECTORY samples/triangle DECLARATIONS shaders/triangle.yaml)
```

```sh
cmake --build --preset windows-msvc-x64-development --target wmoge_generate
cmake --build --preset windows-msvc-x64-development --target wmoge_shaders
```

`wmoge_shaders` compiles changed variants and writes `bin/shaders/<name>.wgshaders`. No other target builds it. It uses the DXC of the Vulkan SDK or the one in `WG_DXC_PATH` and needs the [minimum version](dependencies.md#core-integrations). The cache is in `.wmoge/cache/shaders/` and can be deleted at any time. A Shipping build has no tools of its own. Set `WG_HOST_TOOLS_DIR` to compile its library without names and source.

For direct use, run `wmoge_shader_compiler` without arguments to see its commands.

### Assets

`wmoge_asset_tool` checks, imports, cooks and packages the [assets](design/asset.md) of a project. Its caches are in `.wmoge/cache/assets/` and can be deleted at any time.

```powershell
build/windows-msvc-x64-development/bin/wmoge_asset_tool import games/hospital sources/walls/brick.png --folder textures/walls
build/windows-msvc-x64-development/bin/wmoge_asset_tool bake games/hospital hospital
build/windows-msvc-x64-development/bin/wmoge_asset_tool package games/hospital game.wgroots build/hospital
```

[Engine assets](design/asset.md#engine-content) are always available. List new ones in `engine/assets/CMakeLists.txt`, which copies them beside the tool. The SDK contains the tool as `bin/<configuration>/wmoge_asset_tool`.

`bake` calculates the [light](design/render-gi.md#baking) of one scene, given by its folder below `assets/scenes/`. Cooking and packaging do the same for all missing results. Both need a GPU and the target `wmoge_shaders`.

Run it without arguments to see all commands. It knows scenes, regions and prefabs. New types and components are registered in [its main file](../tools/asset_tool/src/main.cpp) until it loads [plugins](design/asset.md#extensions). The commands themselves are the library function `cooking::run_asset_tool`.

### Projects

The [options sample](../samples/options/main.cpp) starts from a `.wgame` file with typed settings and a small plugin. It needs no window or GPU.

```powershell
build/windows-msvc-x64-development/bin/wmoge_sample_options --project samples/options --store-volume 30
build/windows-msvc-x64-development/bin/wmoge_sample_options --project samples/options
```

The second run starts with the stored volume. The sample keeps its data in the user folders of the OS under `WMOGE Options Sample`.

The [streaming sample](../samples/streaming/main.cpp) cooks a small [scene](design/world.md) and walks through it. The order of its systems is in [`frame/worlds/streaming.yaml`](../samples/streaming/frame/worlds/streaming.yaml). Regions load before their door opens and unload behind the visitor, who carries a lamp and the camera as children. It prints every change, the time to add and unload a large region, and memory leaks. `--entities` sets the size of that region.

```powershell
build/windows-msvc-x64-development/bin/wmoge_sample_streaming --project samples/streaming --entities 20000
build/windows-msvc-x64-development/bin/wmoge_sample_streaming --project samples/streaming --window 1
```

With `--window 1`, `RendererDeferred` draws the walk, debug shapes show the doors, and F1 opens the [debug menu](design/debug-ui.md). Otherwise, the rendering jobs run on a device without a GPU. `samples/streaming/sources/make_box.py` creates the only mesh.

Shipping has no YAML parser and needs a [cooked project](design/app.md#project). `wmoge_add_project(<name> <directory>)` declares one. The explicit target `wmoge_projects` writes `project.wgcooked`, `runtime.wgcooked`, `input.wgcooked` if there are actions, and a copy of the settings to `bin/projects/<name>/`. The files are the same for all platforms. Build the target in Development and copy the folder, or point `WG_HOST_TOOLS_DIR` of the Shipping build to the `bin` folder of a Development build.

### Configurations and linkage

| Configuration | Purpose | Default linkage |
| --- | --- | --- |
| Debug | Step through code with minimal optimization, symbols and diagnostics | Shared |
| Development (default) | Iterate and profile optimized code with symbols, assertions and memory tracking | Shared |
| Shipping | Deliver optimized retail code with development instrumentation disabled by default | Static |

**Development builds use DLLs** (shared libraries on other platforms). Build the engine, development libraries, editor, selected plugins and optional native game module according to the [binary boundaries](architecture.md#modules-and-linkage). Match architecture, compiler, toolchain, ABI, runtime library and layout-sensitive flags across all binaries.

**The final Shipping game must build as one executable.** Statically link the launcher, game code, engine, selected runtime plugins and required non-system libraries. Use the generated [plugin table](design/plugin.md#plugin-definition). Exclude development code and require no separately distributed game or engine DLLs. Ship the [asset manifest and packages](architecture.md#asset-manifest-and-loading) alongside the executable.

Keep linkage selectable independently for validation, including static Development builds. Name presets `<platform>-<compiler>-<arch>-<config>`, e.g. `windows-msvc-x64-development`, `linux-clang-x64-debug` and `macos-clang-arm64-shipping`.

### CMake options and outputs

Register modules and list sources explicitly. Avoid globbing and directory discovery. Use shared functions under `cmake/` to validate [allowed dependencies](architecture.md#runtime-layers) at configure time. Reject cycles and forbidden edges. Preserve the existing `deps/` tree.

| CMake options | Purpose |
| --- | --- |
| `WG_BUILD_EDITOR`, `WG_BUILD_TOOLS`, `WG_BUILD_SAMPLES`, `WG_BUILD_TESTS` | Select workspace targets. Tests default to off. |
| `WG_BUILD_SHARED` | Select shared or static linkage for WMOGE targets. |
| `WG_ENABLE_PROFILING` | `AUTO` (default) enables Tracy in Development only. `ON` or `OFF` overrides all configurations of this build tree. |
| `WG_ENABLE_SIMD` | On by default. `OFF` selects the scalar [SIMD backend](design/math.md#simd) for the whole build and its SDK. |
| `WG_ENABLE_UNITY_BUILD`, `WG_ENABLE_PCH` | Opt into unity builds or per-module precompiled headers. Both default to off. |
| `WG_ENABLE_LTO` | Optional Shipping link-time optimization. |
| `WG_ENABLE_SANITIZERS` | `OFF` (default), `ADDRESS` with undefined behavior checks, or `THREAD`. Linux Debug and Development only. |

Keep [build outputs](design/build-system.md#09-presets-and-outputs) under `build/<preset>/`. Ordinary builds use committed portable generated C++ without running the corresponding generators. Regeneration and CI drift checks require matching host tools. When inputs change, run the `wmoge_generate` target and commit the regenerated files with their inputs. Keep build-specific artifacts out of Git.

Keep all operations accessible directly through CMake. Provide lightweight Python 3.11+ wrappers under `scripts/` for preset-based builds, cleaning, installation and packaging.

### CPU profiling

Include `<wmoge/core/profile.hpp>` and use the [Core macros](design/core.md#profiling). Link `wmoge::engine` to inherit the generated settings and client requirements. In a shared Windows build, keep the matching `TracyClient.dll` beside the executable and engine DLL. Installed consumers can copy all runtime DLLs as in the [linkage sample](../samples/build_check/CMakeLists.txt).

Use the [Tracy version pinned in the audit](dependencies.md#core-integrations). Start the instrumented application, then connect to `127.0.0.1` in the viewer or use `tracy-capture -a 127.0.0.1 -o .wmoge/session.tracy` after creating `.wmoge/`. Collection is on demand. The linkage sample exits quickly, so use a running workload for interactive capture. The client accepts local connections only. Discovery broadcasts, source transfer, system tracing and Tracy crash handling are disabled.

Use a separate build and install directory for profiling-enabled Shipping diagnostics. For example, configure with `cmake --preset windows-msvc-x64-shipping -B build/profile-shipping -DWG_ENABLE_PROFILING=ON`, build with `cmake --build build/profile-shipping` and use `cmake --install build/profile-shipping --prefix build/profile-shipping/sdk`. Keep normal retail packages free of the client.

### Workspace and external games

The [build sample](../samples/build_check/CMakeLists.txt) also works as a standalone consumer. Configure it with the same compiler, configuration and linkage as the SDK. Use separate build directories for each mode.

```sh
cmake -S samples/build_check -B build/consumer-sdk -G Ninja -DCMAKE_BUILD_TYPE=Development -DCMAKE_PREFIX_PATH="$PWD/build/windows-msvc-x64-development/install"
cmake --build build/consumer-sdk
cmake -S samples/build_check -B build/consumer-source -G Ninja -DCMAKE_BUILD_TYPE=Development -DWG_SOURCE_DIR="$PWD"
cmake --build build/consumer-source
```

Use one root `CMakeLists.txt` to configure and build the engine, editor, launcher, plugins, tools and samples. Keep per-module targets and let presets select the required subset.

Export an installable CMake package with `wmogeConfig.cmake` and namespaced imported targets. A separate C++ game repository should be able to point `CMAKE_PREFIX_PATH` at the installation and link the engine without copying its sources. The intended consumer interface is

```cmake
find_package(wmoge CONFIG REQUIRED)
target_link_libraries(my_game PRIVATE wmoge::engine)
```

Prefer the installed package. For source integration, replace `find_package` with `add_subdirectory(path/to/wmoge wmoge-build)` and link the same `wmoge::engine` target. Propagate public include paths, build requirements and transitive dependencies in both modes. Make selected plugins available separately. Content-only games can use the prebuilt launcher.

The engine installation contains public and generated headers in `include/wmoge/`, libraries in `lib/`, package files in `lib/cmake/wmoge/`, executables, tools and runtime DLLs in `bin/`, schemas and shaders under `share/wmoge/`, and selected plugin bundles in `plugins/`. Keep the SDK separate from the retail game distribution.

### Development environments

Support command-line builds, VS Code, Visual Studio and CLion through the same repository presets.

Provide shared launch configurations in `.vscode/launch.json` for the editor, game launcher, samples and runnable tools as targets become available. Resolve executables through CMake Tools and the active preset. Set project working directories and arguments per target. Keep machine-specific paths in local settings.

## Quality and validation

**Write unit tests only when explicitly requested or specified in the task or issue.** Keep them small, simple, deterministic and independent. Focus on `core`, `math` and `io`. No mandatory test plans, integration test infrastructure, mocking frameworks or code coverage reporting.

Use GoogleTest with CTest. Set `WG_BUILD_TESTS` to `OFF` by default. When enabled, build existing `<module>/tests/<name>_test.cpp` files in `wmoge_<module>_tests`. Keep test dependencies out of retail binaries.

On Windows, install the recommended C/C++ and CMake Tools extensions. In VS Code, select **WMOGE All tests (MSVC Debug)** or a single module under Run and Debug. Use **Ctrl+F5** to run or **F5** to debug. The pre-launch tasks configure and build the test executables in a separate directory. Use **Tasks: Run Test Task** to run every suite through CTest with one summary. Add new test modules to the launch configurations and the tests build preset. The equivalent terminal commands use the [bundled GoogleTest sources](dependencies.md#core-integrations).

```sh
cmake --preset windows-msvc-x64-debug-tests
cmake --build --preset windows-msvc-x64-debug-tests
ctest --preset windows-msvc-x64-debug-tests
```

The `<platform>-<compiler>-<arch>-development-tests` presets run the same tests in Development on every platform. CI always runs all existing tests. The `shipping-tests` presets for Windows MSVC and Linux Clang run the runtime tests without development code, so tests of logs, asserts and debug tools need `#if WG_ENABLE_NON_RETAIL` or a narrower switch. On Linux, use `linux-clang-x64-debug-asan` and `linux-clang-x64-debug-tsan` for changes to memory, containers or concurrency.

**Run the checks before pushing to `main`**, because CI reports problems only afterwards. The script uses Python 3.11+, checks formatting, then builds and runs the tests of the current platform. Install its pinned clang-format once, preferably in a virtual environment.

```sh
python -m pip install -r scripts/requirements.txt
python scripts/check.py
```

Use `python scripts/check.py format --fix` to format the sources, or `format` and `tests` to run one check.

Validate functionality manually with samples and demo scenes. Use sample games and scenes for [performance measurement](engineering.md#performance-measurement-and-validation). Defer dedicated benchmarks. Keep GPU-dependent validation manual and outside hosted CI.

## GitHub Actions

Use the same presets locally and in CI. Apply identical checks to human and AI-assisted changes. Cancel superseded PR runs.

| Workflow under `.github/workflows/` | Runs on | Responsibility |
| --- | --- | --- |
| `build.yml` | `main`, PRs, manual | Run the [build matrix](#build-matrix). Skip changes that only touch documentation. |
| `quality.yml` | `main`, PRs, manual | Enforce [clang-format 23.1.1](coding-style.md#formatting). Skip changes that only touch documentation. |
| `docs.yml` | `main` and PRs that change public headers, manual | Generate the [API reference](#api-reference). Publish it only from `main`. |
| `package.yml` | `build-*` tags, manual | Repeat the checks above except documentation, then [package the SDK](#sdk-packages). |

Default CI builds with host tools run `wmoge_check_generated`. Add a curated, initially advisory clang-tidy ruleset to `quality.yml` later.

Require successful builds and formatting before merging external contributions. Default to read-only permissions and grant explicit writes only where needed. Pin actions to commit SHAs and downloaded tools to versions, with checksums where available. Cache compiler outputs and dependencies once build times justify it. Upload logs and diagnostics on failure.

Use [issue templates](../CONTRIBUTING.md#issues-and-milestones) and the [PR template](../.github/pull_request_template.md). Keep automatic assignment, labeling, stale bots, dependency updates and commit message enforcement off initially.

### Build matrix

| Preset suffix | Windows MSVC | Linux Clang | macOS |
| --- | --- | --- | --- |
| `development-tests` | Every run | Every run | Except PRs |
| `development-static`, with the [external consumer](#workspace-and-external-games) | Every run | Every run | |
| `shipping`, to check retail isolation | Every run | Every run | Except PRs |
| `shipping-tests` | Every run | Every run | |
| `debug-asan`, `debug-tsan` with unit tests | | Every run | |

A manual run can add the remaining Debug presets and Linux GCC. Keep workflow steps thin. Put build logic in CMake and shared steps in `.github/actions/`.

### API reference

Doxygen 1.19.0 reads the [configuration](doxygen/Doxyfile) and writes HTML to `build/docs/html`. Add the `include` directory of each new public module to it. Broken comments fail the run. Missing comments do not, because [documentation is selective](coding-style.md#documentation). Run it from the repository root with

```sh
cmake -E make_directory build/docs
doxygen docs/doxygen/Doxyfile
```

**Publish the site as a GitHub Pages artifact. Never commit generated documentation to any branch.** Committing it to `gh-pages` for each change added over 9 GB to the repository. This requires **GitHub Actions** as the Pages source in the repository settings.

### SDK packages

**Build packages only on request.** Ordinary runs publish none. `package.yml` builds the shared Development and static Shipping SDK for each platform and checks each one with the external consumer.

- A manual run keeps the archives as workflow artifacts for 14 days.
- A `build-<name>` tag also publishes them as a GitHub prerelease, e.g. `build-2027-01-15`. These are development snapshots, not [releases](../CONTRIBUTING.md#releases).

Archives are named `wmoge-sdk-<commit>-<preset>.zip`. An SDK requires the exact compiler version that built it.
