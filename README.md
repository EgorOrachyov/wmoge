![WMOGE](docs/media/wmoge-banner-trsp.png)

# WMOGE · Write My Own Game Engine

[![Build](https://github.com/EgorOrachyov/wmoge/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/EgorOrachyov/wmoge/actions/workflows/build.yml)
[![Quality](https://github.com/EgorOrachyov/wmoge/actions/workflows/quality.yml/badge.svg?branch=main)](https://github.com/EgorOrachyov/wmoge/actions/workflows/quality.yml)
[![Docs](https://github.com/EgorOrachyov/wmoge/actions/workflows/docs.yml/badge.svg?branch=main)](https://github.com/EgorOrachyov/wmoge/actions/workflows/docs.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C)
[![WMOGE Source Available License](https://img.shields.io/badge/license-source_available-2463A6)](LICENSE.md)

WMOGE is a personal, source-available C++20 project to build a high-performance 3D game engine and ship a game with it. The project is a way to practice software architecture, explore engine development across disciplines and showcase engineering skills through working software.

## Development status

The rewrite is in active development on `main`. See the [build guide](docs/development.md) and [samples](samples/) for the current implementation. The [original implementation](https://github.com/EgorOrachyov/wmoge/tree/legacy) is archived on `legacy`. Initial development is unversioned.

## Project goals

The target is a **15–30 minute third-person survival horror demo** in a detailed, enclosed environment. Shooting, scarce resources, exploration and puzzles should sustain tension. Resident Evil 4 and Outlast are references for pacing and atmosphere.

The small scope lets us aim for AAA-quality rendering. Lighting, shadows, reflections, materials, volumetrics and post-processing should work together in a playable scene. The game will live in a separate repository and consume WMOGE as a dependency. This repository will contain the engine, editor, tools, plugins, starter templates and samples, including small demo games for testing.

## Architecture and technical direction

WMOGE prioritizes **architecture, modularity and performance**, in that order. The design draws [inspiration](docs/references.md) from RAGE, RE Engine, Northlight and CryEngine. The [architecture](docs/architecture.md#product-structure) separates three parts of a game.

1. **Runtime engine** — reusable C++ systems for simulation, streaming, rendering, physics and audio.
2. **Game systems** — C++ plugins for features such as combat, inventory and enemy behavior. Each game selects the plugins it needs.
3. **Game project** — designer-authored scenes, assets, materials, scripts and cinematics.

The demo targets **60 FPS** while streaming the world continuously. Reference hardware and resolution are still open. WMOGE will implement its own job scheduler, entity component system (ECS) and memory management.

- **Multithreading.** A static job graph coordinates work across threads each frame. Each world schedules its own ECS updates.
- **Data-oriented simulation.** Store components in contiguous batches and process them in parallel when their data dependencies allow.
- **Explicit memory management.** Require zero general-purpose heap allocations in steady-state frames. Use tracked allocators and scratch storage. Exclude allocating STL facilities from runtime code.
- **Resource ownership.** Subsystems own resources in pools and expose typed generational handles to detect stale references.
- **Scripting.** Compile custom scripts to bytecode offline. Give each script instance isolated VM state so a failed script can stop without crashing the game.
- **Direct asset loading.** A custom data definition language (`.wgschema`) generates C++ layouts and metadata without C++ RTTI. Cook assets offline so the runtime can stream world regions asynchronously and decompress data directly into pooled storage.
- **GPU-driven rendering.** Use bindless textures, large shared buffers, compute shaders and indirect draws. Implement Vulkan first and design the rendering hardware interface (RHI) for DirectX 12 and Metal if needed. Hardware ray tracing is optional.

The [cross-platform CMake build](docs/development.md#workspace-and-external-games) will cover the engine, editor, tools and samples on 64-bit Windows, Linux and macOS. External C++ games will use `find_package(wmoge CONFIG REQUIRED)` and link `wmoge::engine`. Keep future ports to Android, iOS, Xbox Series X/S and PlayStation 5 in scope for the architecture.

## Handbook

| Document | What it covers |
| --- | --- |
| [Engineering](docs/engineering.md) | Design approval, project layout, module boundaries and dependency choices |
| [Architecture](docs/architecture.md) | Layers, plugins, worlds, lifecycle, execution, rendering and content pipelines |
| [C++ style](docs/coding-style.md) | Naming, API design, formatting, documentation and implementation conventions |
| [Development](docs/development.md) | Build, unit testing, validation and GitHub Actions |
| [Build system design](docs/design/build-system.md) | CMake targets, linkage, code generation and SDK distribution |
| [Core design](docs/design/core.md) | Foundation APIs, containers, identity and diagnostics |
| [Memory design](docs/design/memory.md) | Allocators, storage lifetime, tracking and budgets |
| [Milestones](docs/milestones.md) | Integration goals, prerequisites and parallel work |
| [AI instructions](AGENTS.md) | Scope, approvals and verification for AI-assisted work |
| [Contributing](CONTRIBUTING.md) | Branches, commits, issues, reviews and releases |
| [References](docs/references.md) | Talks, articles, books and tutorials that inspired WMOGE |

Follow development in [GitHub Issues](https://github.com/EgorOrachyov/wmoge/issues). Please read the [Code of Conduct](CODE_OF_CONDUCT.md).

## License

The [WMOGE Source Available License](LICENSE.md) permits free development of private and commercial games. Obtain a commercial agreement before commercial release or monetization, whichever comes first. Private commercial engine forks are prohibited. Third-party dependencies retain their own licenses.

Pricing and royalties are pending. See the [licensing guide](docs/licensing.md) for examples, contribution rules and how to lock in pricing once published.
