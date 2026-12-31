# Dependency injection

[Architecture](../architecture.md#application-composition) · [Lifecycle](../architecture.md#lifecycle) · [Core](core.md) · [Build system](build-system.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`di` is one L0 runtime module under `engine/code/runtime/di/` and depends only on `core`. It composes long-lived application services at startup. It turns registrations into a validated graph, constructs the required services, then initializes them and unwinds in reverse. Public headers live under `include/wmoge/di/` and use namespace `wmoge::di`.

The [architecture](../architecture.md#dependencies-and-registration) defines composition rules and constructor conventions. This document defines the API that enforces them. Resolution ends with initialization, so DI has no per-frame cost and offers no runtime lookup.

Exclude scopes, transient or lazy services, setter injection, provider collections, named bindings, aliases and child containers. Worlds, resources and jobs come from initialized managers and pools.

| Header | Type | Responsibility |
| --- | --- | --- |
| `service_traits.hpp` | `ServiceTraits<T>` | Stable identity of a contract |
| `service_binding.hpp` | `Maybe<T>` | Optional dependency marker and type-erased binding operations. Included by the registry |
| `service_registry.hpp` | `ServiceRegistry` | Temporary bindings, roots and startup values |
| `service_container.hpp` | `ServiceContainer` | Validation, ordering, storage and object lifetime |
| `service_lifecycle.hpp` | `ServiceLifecycle` | Initialization, rollback and shutdown |
| `core_services.hpp` | — | Traits for Core contracts such as `Allocator` and `SystemAllocator`, because Core cannot depend on DI |

## Module integration

Runtime modules above L0 and plugins may depend on `di` to publish services. Within a module, only two kinds of files include it.

- `<module>_services.hpp` declares the traits and registration function. It includes `service_traits.hpp` and forward-declares `ServiceRegistry`.
- `<module>_services.cpp` implements the registration function with the full registry API.

Service classes and their headers never include DI. Unit tests, when requested, construct services directly.

```cpp
// render_services.hpp
namespace wmoge {

    template<>
    struct di::ServiceTraits<render::RenderSystem> {
        static constexpr StringView NAME = "render.system";
    };

} // namespace wmoge

namespace wmoge::render {

    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc);

} // namespace wmoge::render

// render_services.cpp
void register_services(di::ServiceRegistry& registry, const RenderSystemDesc& desc) {
    registry.bind<RenderSystem>()
        .to<DefaultRenderSystem>()
        .with<rhi::Device, jobs::JobSystem, di::Maybe<DebugDraw>>()
        .lifecycle(desc);
}
```

### Service identity

Every type named in `bind`, `with` or `require` is a contract and needs a `ServiceTraits` specialization. A missing one is a compile error. An implementation bound behind an interface needs none.

`NAME` is a static, lowercase, qualified name whose prefix is the module or plugin. Its `StringId` is the service ID in every binary. Detect hash collisions by comparing names. DI cannot reliably detect two different types that declare the same name, so prefixes must stay unique. Renaming a service breaks compatibility with existing plugin binaries.

## Registration

`ServiceRegistry` borrows an allocator. `initialize(desc)` reserves storage from `ServiceRegistryDesc`, which defaults to 256 bindings, 1,024 dependency edges and 64 KiB of startup values. Registration never grows it.

| Binding | Meaning |
| --- | --- |
| `bind<T>().to<Impl>()` | Construct `Impl`, which is `T` or derives publicly from it |
| `bind<T>().to_self()` | Construct the concrete `T` |
| `bind<T>().to_factory(function)` | Construct the value returned by a captureless `Impl function(Deps...)` directly in container storage, without a move. Reserve for construction that `with` cannot express |
| `bind<T>().to_instance(object)` | Borrow an external object, which must outlive the container. Accepts no dependencies or lifecycle |
| `replace<T>()` | Substitute the entire existing binding, then continue as with `bind` |
| `require<T>()` | Declare a root |

**Dependencies.** `with<Deps...>(values...)` lists constructor parameters in order. `T` passes `T&`. `Maybe<T>` passes `T*`, which is null when `T` has no binding. Omit `with` for a default constructor. Check at compile time that the implementation can be constructed from exactly these arguments.

The trailing `values` carry identity that a constructor needs before initialization. The main case is a `MemoryDomainId`, which lets a service own a `SystemAllocator` charged to [its own domain](memory.md#domains-and-budgets) and bind its containers to it. Accept only trivially copyable types, checked at compile time. Never pass settings, pointers or views this way. Settings belong in the lifecycle descriptor, where `initialize` validates them.

**Lifecycle.** `lifecycle()` or `lifecycle(desc)` requires both `Status initialize()` or `Status initialize(const Desc&)`, and `void shutdown()`. Check both signatures at compile time. The registry copies the descriptor. Anything it borrows must remain valid until initialization finishes. Services without fallible work omit the hook.

**Duplicates and replacement.** A second `bind` for a contract is an error that reports both origins. Only application profiles call `replace`, after registering modules and plugins. It requires an existing binding and can be used once per contract. The replacement keeps the original registration position. This suits null backends and tool profiles.

**Several providers.** Each contract has one provider. Extension points such as ECS systems use a domain service like [`ecs::Registry`](ecs.md#registry). Contributors receive it as a dependency and register during initialization. The domain service defines ordering and conflicts, then freezes before execution starts. Asset importers and other parts for tools do not use DI. Plugins add them [before it starts](plugin.md#development-parts).

**Errors.** Fluent calls record errors instead of returning them. `construct` reports all recorded errors and builds nothing.

## Resolution and construction

`ServiceContainer` borrows an allocator. `construct(registry)` performs these steps on the calling thread.

1. **Collect.** Start from the declared roots and follow dependencies. Include a `Maybe` dependency whenever it is bound, even if nothing else requires it. To omit it, the application leaves out its registration. Leave unreachable bindings unconstructed.
2. **Validate.** Report recorded errors, missing dependencies and roots, name collisions and cycles, including cycles through `Maybe`. Collect independent findings before failing.
3. **Order.** Place dependencies before consumers. Among services that are ready, choose the earliest registration. Identical registrations always give the same order.
4. **Allocate.** Compute offsets with checked sizes and alignment, then request one block for all instances.
5. **Construct.** Construct each service in order and store its contract pointer, converted from the implementation type.

Validation and allocation precede every constructor, so a failed `construct` leaves no live services. Constructors only bind dependencies. They must not call them, because nothing is initialized yet.

```text
Service resolution failed: missing binding
  game.session -> render.system -> rhi.device
  required by render.system, registered at render_services.cpp:14
```

Return a `Status` and log details once through the bootstrap logger. Include source locations according to the [Core configuration](core.md#configuration-defaults).

`get<T>()` returns a root as `T&` with one hash lookup. Only contracts declared with `require` are accessible, and this is enforced in every build. The list of roots therefore shows every direct access in one place. Application code uses it to start the main loop. Never pass the container to a service.

`destroy()` destroys services in reverse construction order through their concrete types, so contracts need no virtual destructor for DI. It then releases the block. Borrowed instances are untouched. The destructor calls `destroy()`.

## Lifecycle

`ServiceLifecycle` runs hooks separately from object lifetime. It borrows an allocator for its records.

```mermaid
stateDiagram-v2
    [*] --> Constructed
    Constructed --> Attempted: initialize starts
    Attempted --> Initialized: success
    Attempted --> Stopped: failure, then shutdown
    Initialized --> Stopped: shutdown
    Constructed --> [*]: destroy
    Stopped --> [*]: destroy
```

- `initialize(registry, container)` runs hooks in construction order and stops at the first failure. It then shuts down every attempted service in reverse, including the failed one, and returns the original status.
- `shutdown()` stops all attempted services in reverse order. Repeated calls do nothing. The destructor calls it.
- `shutdown()` on a service must tolerate a partially completed `initialize()`. It cannot fail. Drain asynchronous work before starting the unwind, as the [architecture](../architecture.md#lifecycle) requires.

DI initializes services serially. Parallel initialization would need explicit thread affinity and is deferred.

```cpp
di::ServiceRegistry registry(allocator);
WG_TRY(registry.initialize({}));

registry.bind<SystemAllocator>().to_instance(allocator);
jobs::register_services(registry, settings.jobs);
rhi_vulkan::register_services(registry, settings.device);
render::register_services(registry, settings.renderer);
registry.require<render::RenderSystem>();

di::ServiceContainer container(allocator);
WG_TRY(container.construct(registry));

di::ServiceLifecycle lifecycle(allocator);
WG_TRY(lifecycle.initialize(registry, container));
registry.release();

run(container.get<render::RenderSystem>());
```

Declare the lifecycle after the container so that automatic destruction shuts services down before destroying them, including on early return. Destroying a container while its services are still running is fatal in every build.

## Ownership and constraints

| Concern | Contract |
| --- | --- |
| Lifetime | The allocator and external instances outlive the container. The registry lives through lifecycle initialization. `release()` then frees all registrations and startup values |
| Addresses | Services never move. All three DI types are non-copyable and non-movable |
| Threads | Register, construct, initialize and shut down on one thread. A constructed container is immutable |
| Allocation | One block for services, bounded registry storage and small temporary graph storage. Everything goes through the supplied allocator during startup |
| Plugins | Bindings hold function pointers into the registering binary. [Plugin libraries](plugin.md#lifetime) stay loaded until the process exits and pass a [build check](plugin.md#build-compatibility) before registration |
| Retained data | Shipping keeps instance, destruction, root and lifecycle records. Debug and Development also keep names, edges and origins as a read-only graph for inspection |

Startup cost scales with bindings and edges and is irrelevant at the expected scale of a few hundred services. Prefer simple algorithms.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| External `ServiceTraits` | Keeps service classes free of DI and works across DLLs. Costs one declaration per contract | A static member puts metadata in each class. Compiler type names vary and change on rename |
| Lifecycle in `di`, declared on bindings | M02 samples and small tools get ordered rollback without `app` | Placing it in `app` delays it to M04. A lifecycle base class is intrusive |
| Domain registries for several providers | Keeps the container small and gives each domain its own ordering rules | Injected collections need ordering and storage rules. Named bindings leak names into consumers |
| Duplicates fail, explicit `replace` | Conflicts surface at startup while applications can still substitute backends | Forbidding replacement forces applications to skip module registrations. Last-wins hides conflicts |
| Service modules may depend on `di` | Modules own their registrations. The dependency stays in two files per module | DI inside `core` burdens every Core user. Separate composition targets move registration away from its owner |
| Explicit `with` lists | Clear errors and no constructor introspection. The list repeats the constructor signature and is checked against it | Deducing constructors needs template tricks, fails with overloads and gives poor errors. Declaring lists in classes adds DI metadata to every service |
| Root-only `get` | Prevents use of the container as a service locator | Unrestricted lookup is convenient but hides dependencies. A single entry point forces wrapper classes on tools and samples |
| Constructor values limited to trivially copyable identity | Supports per-service memory domains while each contract keeps one provider. Settings stay validated in one place | Arbitrary values bypass descriptor validation. Captureless factories cannot receive a runtime domain. One shared allocator prevents budgets per subsystem |
