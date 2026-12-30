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
| `WG_ENABLE_LTO`, `WG_ENABLE_SANITIZERS` | Optional Shipping link-time optimization or development sanitizer presets. |

Keep [build outputs](design/build-system.md#09-presets-and-outputs) under `build/<preset>/`. Ordinary builds use committed portable generated C++ without running the corresponding generators. Regeneration and CI drift checks require matching host tools. When inputs change, run the planned `wmoge_generate` target and commit the regenerated files with their inputs. Keep build-specific artifacts out of Git.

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

Validate functionality manually with samples and demo scenes. Use sample games and scenes for [performance measurement](engineering.md#performance-measurement-and-validation). Defer dedicated benchmarks. Keep GPU-dependent validation manual and outside hosted CI.

## GitHub Actions

Use the same presets locally and in CI. Apply identical checks to human and AI-assisted changes. Run on pushes to `main`, pull requests targeting `main` and manual dispatch. Include Windows and Linux on every run. Include macOS only on pushes to `main` and manual runs. Cancel superseded PR runs.

| Workflow under `.github/workflows/` | Responsibility |
| --- | --- |
| `build.yml` | Automatically validate both Development linkage modes and compile Shipping runtime targets to check retail isolation. Verify generated C++ with host tools once available. Run existing unit tests when enabled. Offer full Debug and Shipping builds on manual dispatch. |
| `quality.yml` | Enforce [clang-format 23.1.1](coding-style.md#formatting) and run a curated, initially advisory clang-tidy ruleset on handwritten first-party code. |
| `docs.yml` | Generate Doxygen HTML. Publish to `gh-pages` only from `main`. |

Require successful builds and formatting before merging external contributions. Default to read-only permissions and grant explicit writes only where needed. Pin third-party actions to commit SHAs. Cache compiler outputs and dependencies where beneficial. Upload logs and diagnostics on failure.

Use [issue templates](../CONTRIBUTING.md#issues-and-milestones) and the [PR template](../.github/pull_request_template.md). Keep automatic assignment, labeling, stale bots, dependency updates and commit message enforcement off initially. Defer [releases](../CONTRIBUTING.md#releases) until a working product exists.
