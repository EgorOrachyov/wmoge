# WMOGE build system

**Status** — Approved design for the rewrite. See the [development guide](../development.md) for developer workflows and [architecture](../architecture.md#runtime-layers) for module boundaries.

## M01 scope

Implement reusable build infrastructure and validate it with minimal compilation targets and an external consumer. Exercise module checks, static and shared linkage, installation and package discovery. The sections below also describe later integration points. Implement schema generation, plugin loading, asset cooking and game packaging with their respective subsystems.

## 01. Organization

The root `CMakeLists.txt` orchestrates the engine, editor, launcher, plugins, tools and samples. Use CMake 3.28+ and `PROJECT_IS_TOP_LEVEL` to support standalone and embedded builds. Keep settings target-local so embedding WMOGE leaves the parent project's flags, definitions and include paths intact.

Use functions with public prefix `wmoge_` and internal prefix `_wmoge_`. Prefix options with `WG_`. Introduce helpers under `cmake/` as needed, without an external CMake framework or mandatory Python wrapper.

| Files under `cmake/` | Responsibility |
| --- | --- |
| `wmoge_options.cmake`, `wmoge_platform.cmake`, `wmoge_compiler.cmake` | Options, platform checks and compiler policy targets |
| `wmoge_module.cmake`, `wmoge_modules.cmake` | Module registration and independent dependency allowlist |
| `wmoge_plugin.cmake`, `wmoge_dependencies.cmake` | Plugin composition and third-party adapters |
| `wmoge_install.cmake`, `wmogeConfig.cmake.in` | SDK installation and package discovery |

## 02. Modules and validation

Register modules, plugins and files explicitly. Each module owns a `CMakeLists.txt` and one primary target. Use `OBJECT` libraries in both linkage modes and `INTERFACE` for explicitly declared `HEADER_ONLY` modules.

| Category | CMake target ID | Alias or output |
| --- | --- | --- |
| Internal module | `wmoge_module_core` | `wmoge::core` |
| Aggregate library | `wmoge_engine` | `wmoge::engine` |
| Plugin | `wmoge_plugin_rhi_vulkan` | `wmoge::plugin::rhi_vulkan` |
| Executable | `wmoge_exe_editor` | `wmoge_editor` executable |
| Dependency wrapper | `wmoge_dep_lz4` | `wmoge::deps::lz4` |

Reserve SDK names for aggregates and selected plugin APIs. Keep module targets and dependency wrappers internal. If a module name conflicts with an SDK alias, use its full target ID internally. For example, `wmoge_module_editor` contributes to the `wmoge_editor` library exported as `wmoge::editor`.

**First pass.** `wmoge_add_module()` records target properties without requiring dependency order. Apply compiler policies and build definitions automatically.

| Arguments | Contract |
| --- | --- |
| `NAME`, `DOMAIN`, `LAYER` | Globally unique module name, domain `runtime`, `dev` or `editor`, numeric layer for runtime modules |
| `PUBLIC_HEADERS`, `PRIVATE_SOURCES` | Explicit lists including generated files. Expose `include/` and keep `src/` private. |
| `PUBLIC_DEPS`, `PRIVATE_DEPS` | Use public visibility for dependencies in public headers. Default other dependencies to private. |
| `PUBLIC_EXTERNAL_DEPS`, `PRIVATE_EXTERNAL_DEPS` | Separate third-party requirements from module edges. Public exposure needs explicit approval. |
| `SCHEMAS`, `SHADERS` | Explicit schema inputs and separate shader inputs or a dedicated shader helper |

**Second pass.** Resolve both public and private edges at configure time. Validate against the [allowed direct dependencies](../architecture.md#runtime-layers) declared independently via `wmoge_allow_dependencies()`. Layer checks alone cannot enforce that `ecs` and `rhi` use only `core` and `di`.

Reject missing targets, duplicate names, cycles, upward edges, runtime dependencies on development or editor code, development dependencies on editor code and engine dependencies on concrete plugins. Allow approved acyclic same-layer edges. Report the offending dependency chain and rule with `FATAL_ERROR`. Defer optional Mermaid graph export until needed.

## 03. Static and shared linkage

`WG_BUILD_SHARED` selects linkage independently of configuration. Aggregate enabled module objects once per binary boundary. Keep identical public APIs in both modes.

| Boundary | Aggregate target or output | Export macro |
| --- | --- | --- |
| Runtime | `wmoge_engine` | `WG_ENGINE_API` |
| Development | `wmoge_development` | `WG_DEVELOPMENT_API` |
| Editor | `wmoge_editor` library | `WG_EDITOR_API` |
| Plugin | One runtime library and optional development library | `WG_PLUGIN_API`, plugin-specific exports such as `WG_INVENTORY_API` for public contracts |
| Native game | Optional game library | `WG_GAME_API` |

- **Shared.** Use native `.dll`, `.so` or `.dylib` outputs. Compile participating objects as position-independent where required. Hide symbols by default, generate visibility definitions through CMake and export explicitly. Define and export the constructor and destructor of an exported class with virtual functions in a source file, because other binaries cannot reach its virtual table. Load selected plugins dynamically. Keep runtime binaries independent of development and editor libraries.
- **Development library.** `wmoge_development` combines all development modules and links to `wmoge_engine`. Tools, the editor and [development parts of plugins](plugin.md#development-parts) link to it, so none has its own copy. Only the schema compiler links just the modules it needs, because the others may not compile before it has updated their generated code. Interfaces of the library may pass [allocating STL types](../architecture.md#modules-and-linkage) to plugins.
- **Static.** Produce one engine archive containing enabled runtime modules. Export macros expand to nothing. Generate a [plugin table](plugin.md#plugin-definition) per executable with the entry point and dependencies of each selected plugin. Link the final Shipping game, launcher, engine, selected runtime plugins and required non-system libraries into **one executable**.
- Internal composition helpers may link only required module subsets for tools and lightweight applications. Never include the same engine objects twice in an application, including across shared libraries.
- Propagate each `OBJECT` module's third-party link requirements to its aggregate. Resolve private dependencies at the shared-library boundary. For static archives, carry required libraries through to the final link and make them resolvable from the installed SDK without leaking private compile settings.
- Match toolchain, ABI and runtime library across participating targets and dependencies. Select the Windows CRT by configuration and linkage.

| Configuration | Shared | Static |
| --- | --- | --- |
| Debug | `/MDd` | `/MTd` |
| Development | `/MD` | `/MT` |
| Shipping | `/MD` | `/MT` |

## 04. Compiler policies and configurations

Centralize flags on internal `INTERFACE` targets. Use generator expressions for native Debug, Development and Shipping configurations on single- and multi-config generators. Explicitly map imported third-party configurations. Reject unsupported platforms, architectures, compiler versions and configurations at configure time.

| Compiler minimum | First-party defaults |
| --- | --- |
| MSVC, Visual Studio 2022 17.8 | `/W4 /WX /permissive- /Zc:preprocessor` |
| GCC 13, Clang 17, AppleClang 15 | `-Wall -Wextra -Wpedantic -Werror` |

Require standard C++20, UTF-8 source and execution encoding, no exceptions and no native RTTI. Selectively enable shadowing, conversion and undefined-macro warnings. Keep warnings as errors in CI and by default locally, with a local `WG_ENABLE_WARNINGS_AS_ERRORS` override. Enable parallel compilation and compile command databases where supported.

| Policy | Debug | Development (default) | Shipping |
| --- | --- | --- | --- |
| Optimization | Off | `/O2` or `-O2` | `/O2` or `-O3` |
| Symbols | Full | Full | Separate, excluded from retail by default |
| Default linkage | Shared | Shared | Static |
| Assertions, allocation tracking, expensive validation | On | On | Off |
| Profiling | Optional | On | Optional |
| Statistics | On | On | Optional |
| Logging | All levels | All levels | Restricted |
| LTO | Off | Off | Optional |
| Sanitizers | Optional | Optional | Off |

Preserve frame pointers in Debug and Development. Use precise floating-point semantics by default. Localize measured exceptions. Target SSE2 on x64 and NEON on ARM64. Gate optional AVX2 and newer paths on runtime capability checks. Avoid `-march=native` in distribution builds.

Keep detection in standalone handwritten [`environment.hpp`](core.md#environment-and-values). Generate `wmoge/core/config.hpp` per configuration and include `environment.hpp` from it. Keep generated `export.hpp` independent. Define boolean switches as 0 or 1. Select exactly one of `WG_BUILD_DEBUG`, `WG_BUILD_DEVELOPMENT`, `WG_BUILD_SHIPPING`. Publish `WG_BUILD_SHARED` and `WG_ENABLE_` switches for `ASSERTS`, `PROFILING`, `MEMORY_TRACKING`, `VALIDATION`, `LOGGING`, `STATS` and `NON_RETAIL`.

Resolve the [profiling option](../development.md#cpu-profiling) per configuration. Generate matching `WG_ENABLE_PROFILING` and `WG_USE_TRACY` values and propagate the same selection through the public Core dependency and SDK. Exclude Tracy headers and client linkage when disabled. Generate `WG_LOG_MIN_LEVEL` according to [Core defaults](core.md#configuration-defaults) (0 for info, 1 for warnings, 2 for errors).

## 05. Third-party dependencies

Preserve `deps/` unchanged until explicitly approved. Maintain the [dependency audit](../dependencies.md) with each library's classification, purpose, source URL, pinned revision, license, integration scope and support for runtime use, static distribution and custom allocators.

- Require approval for additions. Prefer maintained open-source GitHub projects. Review licenses, preserve attribution and document upstream patches. Follow the [allocator policy](../engineering.md#runtime-contract).
- Configure only required libraries. Prefer vendored `add_subdirectory()`, use `find_package()` for SDKs and wrap incompatible projects in `cmake/dependencies/<name>.cmake`. Ordinary configuration works offline. Optional pinned `FetchContent` for approved development libraries defaults to off.
- Normalize targets as `wmoge::deps::<name>`. Prefer static linkage with compatible PIC, CRT and ABI. Disable vendor examples, tests, benchmarks and install rules by default. Mark includes `SYSTEM` and isolate first-party flags and formatting.
- Keep backend libraries private to their implementations and development dependencies out of retail. Require explicit review and a wrapper for public exceptions such as header-only libraries.
- Apply the [Core integration decisions](../dependencies.md#core-integrations). Propagate required public includes, definitions and link dependencies through the SDK. With Tracy enabled, share one client across instrumented DLLs or link it once into the static application. Keep ordinary Shipping builds free of Tracy.

## 06. Plugins and executables

Each plugin owns a root `CMakeLists.txt` and YAML `.wgplugin`. CMake declares build dependencies. The descriptor owns runtime identity, capabilities, content and dependencies. Plugin dependencies appear in both, because static builds use CMake and shared builds the descriptor. A build step compares them without parsing YAML at CMake configure time. The [plugin design](plugin.md) defines loading and registration.

- `wmoge_add_plugin()` declares a globally unique name, domain, internal modules and explicit module, external and plugin dependencies. Default to private dependencies. Use only public engine APIs. Support multiple modules, development-only and editor-only plugins, and plugins from external games.
- `wmoge_select_plugins()` selects plugins for one executable and generates its [table](plugin.md#plugin-definition). `wmoge_link_plugins()` links the public interface of a plugin directly, as tests of one plugin do.
- `wmoge_add_plugin()` links plugins of the domains `dev` and `editor` to `wmoge_development` in addition to the engine.
- `wmoge_add_asset_tool(<name> PLUGINS <plugin>...)` builds an [asset tool](asset.md#extensions) with the given plugins and their development parts. Static builds of a game need their own. In shared builds, `wmoge_asset_tool` loads the plugins of any project.
- Name targets `wmoge_plugin_rhi_vulkan` and `wmoge_plugin_rhi_vulkan_dev`, with aliases `wmoge::plugin::rhi_vulkan` and `wmoge::plugin::rhi_vulkan_dev`. Separate compiling a plugin from selecting it for an application.
- `wmoge_add_executable()` declares name, type, sources, modules and plugins. Types are `launcher`, `editor`, `tool`, `sample` and `game`. Reuse named selections through `wmoge_define_plugin_set()`. Resolve transitive requirements and reject direct or indirect cycles and incompatible platforms.
- Support console, windowed and headless applications. Headless targets may omit graphics. Set working directories and debugger arguments per target. Stage required shared libraries automatically, selected plugins under `bin/plugins/<domain>/` and optional runtime data separately. Defer live DLL replacement.
- Use executable output names such as `wmoge_launcher`, `wmoge_editor`, `wmoge_asset_tool`, `wmoge_shader_compiler` and `wmoge_sample_triangle`. Keep executable and library target IDs distinct. External games choose their own names.

## 07. Generated code and retail isolation

**Commit portable generated C++ for now** so ordinary builds can use a checkout without bootstrapping generators. Keep the generation path suitable for a later switch to build-time generation.

| Location | Contents |
| --- | --- |
| `<module>/generated/include/wmoge/<module>/` and `<module>/generated/src/` | Tracked `.generated.hpp` and `.generated.cpp` files for schema types, serialization, validation, reflection, portable shader bindings and module registration where needed |
| `build/<preset>/generated/<config>/` | Configuration headers, visibility definitions, compiled shaders, target-specific reflection and bindings, binaries and application-specific registration tables. Never commit these outputs. |

Compile explicit generated sources in their owning modules with normal visibility and warnings. Keep warning exceptions narrow. Exclude generated files from manual formatting and static analysis. Regenerate through `wmoge_generate`, commit inputs and updated outputs together, and have CI verify regeneration leaves no differences, including missing or extra files.

Regeneration and CI verification require host generators. Bootstrap these C++20 tools from handwritten foundations independent of generated modules or supply matching prebuilt tools via `WG_HOST_TOOLS_DIR`, including for cross-compilation and external games. Python remains optional automation. Keep cooking and packaging separate from ordinary compilation through explicit targets.

Use `configure_file()` for configuration-independent templates and `file(GENERATE)` for configuration-dependent content. For build-time generation, use `add_custom_command(OUTPUT ...)` with explicit inputs, dependencies, byproducts and depfiles. Keep tracked snapshots outside ordinary clean rules. Run independent inputs in parallel, aggregate per module where necessary and regenerate only affected outputs. Preserve unchanged timestamps, require deterministic output and fail immediately with source locations.

**Retail boundary.** Set `WG_ENABLE_NON_RETAIL` to 1 in Debug and Development and 0 in Shipping. Prefer separate development modules and translation units. Exclude them and their dependencies from retail targets. In shared source files, guard every non-retail include, declaration, implementation and metadata block with `#if WG_ENABLE_NON_RETAIL` in handwritten and generated code alike. Keep cooked layouts identical across configurations and free of editor fields. Compile Shipping in CI to catch leaks.

## 08. Installation and external games

Prefer a relocatable `find_package(wmoge CONFIG REQUIRED)` SDK. Support `add_subdirectory()` with the same consumer targets. Export `wmoge::engine`, `wmoge::development`, `wmoge::editor` and selected plugin targets independently. Propagate required features, ABI definitions and transitive dependencies. Keep private headers, warning policies and absolute build-machine paths out of exports.

| Install components | SDK contents |
| --- | --- |
| `Runtime`, `Development`, `Editor` | `bin/`, `lib/`, public and generated headers in `include/wmoge/`, package configuration and reusable helpers in `lib/cmake/wmoge/` |
| `Tools`, `Plugins` | Host tools and generators in `bin/`, selected bundles in `plugins/` |
| `Content` | Assets, configuration, schemas and shaders under `share/wmoge/` |

Include required notices under `licenses/`. Separate configuration-dependent binaries, libraries and headers within one SDK root. Identify distributed SDK builds by Git commit and ABI revision until semantic versioning begins. Local builds omit the commit from the [build ID](plugin.md#build-compatibility) to avoid full rebuilds. Validate consumer architecture, compiler and ABI compatibility.

Expose executable helpers and `wmoge_add_game(NAME ... PROJECT_FILE ... PLUGINS ...)` for native games with their own schemas and plugins. Content-only games use the prebuilt launcher without CMake. Games own their builds, generated files, caches, content and configuration. Never modify the installed SDK.

Provide a dedicated game packaging target for the executable, cooked project descriptor, asset manifest, packages, configuration and licenses. CI archives the installed SDK [on request](../development.md#sdk-packages). Defer CPack until installers or component packages are needed.

## 09. Presets and outputs

Commit a root `CMakePresets.json` including platform files under `cmake/presets/`. Use hidden base presets, inheritance and platform conditions. Share configure, build and test presets between developers and CI. Prefer Ninja, with optional Visual Studio and Xcode presets.

Use `<platform>-<compiler>-<arch>-<config>`. Provide Debug, Development and Shipping for Windows MSVC x64, Linux Clang x64 and macOS AppleClang ARM64. Add optional GCC, clang-cl, linkage and sanitizer variants, e.g. `windows-msvc-x64-development-static`, `linux-clang-x64-debug-asan` and `linux-clang-x64-debug-tsan`.

Keep compiler paths, SDK locations, parallelism and optional feature overrides in ignored `CMakeUserPresets.json`. Allow SDK environment variables. Avoid machine-specific paths and fixed job counts in shared presets.

| Under `build/<preset>/` | Purpose |
| --- | --- |
| `bin/`, `lib/` | Executables, runtime libraries, selected plugins, archives and import libraries |
| `generated/<config>/`, `intermediate/` | Build-specific generation and project-managed temporary files |
| `install/`, `packages/`, `reports/` | Staged SDK, distribution archives and build, analysis and test diagnostics |

Separate configuration-dependent outputs for multi-config generators. Keep DDC, cooked content, logs and profiling captures under each project's `.wmoge/`. Clean build outputs, staged SDKs and project caches independently. Never clean committed generated sources.
