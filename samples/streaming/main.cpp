// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/ddc/cache_source.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/ecs_services.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/project/runtime_loader.hpp>
#include <wmoge/runtime/runtime.hpp>
#include <wmoge/runtime/runtime_services.hpp>
#include <wmoge/runtime/simulation_settings.generated.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/schema/schema_services.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/simulation_systems.hpp>
#include <wmoge/streaming/streaming_source.generated.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/spawn.hpp>
#include <wmoge/world/world_manager.hpp>
#include <wmoge/world/world_services.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

    using namespace wmoge;
    using namespace wmoge::streaming;
    using world::RegionState;

    constexpr auto     FRAME_TIME    = std::chrono::microseconds(16'667);
    constexpr u32      MAX_FRAMES    = 60 * 60;
    constexpr f32      END_OF_WALK   = 150.0f;
    constexpr u32      MAX_ENTITIES  = 1u << 20;
    constexpr f32      CRATE_SECONDS = 1.0f;
    constexpr f32      MAX_DISTANCE  = 1.5f; ///< Of the lamp, which is drawn up to one tick late.
    constexpr StringId REGIONS[]     = {"lobby"_sid, "storage"_sid, "warehouse"_sid};
    constexpr u32      WAREHOUSE     = 2;
    constexpr char     STATE_NAMES[] = "Unloaded  Loading   Ready     ActivatingActive    Failed    ";

    class ConsoleSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
        }
    };

    /** @brief World data with everything that systems share. */
    struct Shared {
        static constexpr StringView NAME = "wmoge.streaming.Shared";

        f32 visitor_position = 0.0f;
        f32 camera_position  = 0.0f; ///< Where the lamp of the visitor is drawn.
    };

    void walk(
        ecs::Context&                                                                        context,
        ecs::Query<ecs::Write<world::Transform>, ecs::Read<Walker>, ecs::WriteWorld<Shared>> query
    ) {
        query.each([&](world::Transform& transform, const Walker& walker) {
            transform.value.translation.x += walker.speed * context.delta_time;
            query.write_data<Shared>().visitor_position = transform.value.translation.x;
        });
    }

    /** @brief Stands for a camera, which moves once per frame instead of once per tick. */
    void follow_lamp(
        ecs::Context&,
        ecs::Query<ecs::Read<simulation::DrawTransform>, ecs::With<Lamp>, ecs::WriteWorld<Shared>> query
    ) {
        query.each([&](const simulation::DrawTransform& drawn) {
            query.write_data<Shared>().camera_position = drawn.value.translation.x;
        });
    }

    void open_doors(
        ecs::Context&,
        ecs::Query<
            ecs::Read<world::Transform>,
            ecs::Write<Door>,
            ecs::ReadWorld<Shared>,
            ecs::Send<world::RegionRequest>> query
    ) {
        query.each([&](const world::Transform& transform, Door& door) {
            const f32 distance = std::abs(transform.value.translation.x - query.read_data<Shared>().visitor_position);
            const RegionState state = distance < door.active_distance  ? RegionState::Active
                                      : distance < door.ready_distance ? RegionState::Ready
                                                                       : RegionState::Unloaded;
            if (door.requested != static_cast<u32>(state)) {
                door.requested = static_cast<u32>(state);
                query.send_to_world(
                    world::RegionRequest{.region = door.region, .requester = "door"_sid, .state = state}
                );
            }
        });
    }

    void drop_crates(ecs::Context& context, ecs::Query<ecs::Read<world::Transform>, ecs::Read<Spawner>> query) {
        query.each([&](ecs::Entity entity, const world::Transform& transform, const Spawner& spawner) {
            for (u32 i = 0; i < spawner.count; ++i) {
                world::SpawnDesc desc{.transform = transform.value, .same_region_as = entity};
                desc.transform.translation.z += static_cast<f32>(i);
                const ecs::Entity crate = world::spawn(context, spawner.prefab.handle(), desc);
                context.commands().add(crate, Crate{static_cast<f32>(i)});
                context.commands().add(crate, simulation::Lifetime{CRATE_SECONDS});
            }

            context.commands().remove<Spawner>(entity);
        });
    }

    [[nodiscard]] f64 get_milliseconds(platform::Clock::time_point begin) {
        return std::chrono::duration<f64, std::milli>(platform::Clock::now() - begin).count();
    }

    [[nodiscard]] Status add_components(scene_tools::ComponentRegistry& components) {
        serialization_tools::Diagnostics diagnostics;
        const bool is_ok = components.add<Walker>(diagnostics) && components.add<Lamp>(diagnostics)
                           && components.add<DoorSource>(diagnostics) && components.add<SpawnerSource>(diagnostics)
                           && components.add<Crate>(diagnostics);
        return is_ok ? StatusCode::Ok : StatusCode::InvalidArgument;
    }

    /** @brief Write a region with many crates, which would be too large for the repository. */
    [[nodiscard]] Status write_warehouse(io::FileSystem& files, u32 entity_count) {
        std::string text =
            "type: wmoge.world.Region\nid: a993f237-3dcc-4db1-aebe-bd7f68a844fe\nversion: 1\ndata:\n  nodes:\n";
        for (u32 i = 0; i < entity_count; ++i) {
            text += "    - { id: " + std::to_string(i + 1) + ", transform: { translation: [" + std::to_string(i % 100)
                    + ", 0, " + std::to_string(i / 100) + "] }, components: { wmoge.streaming.Crate: {} } }\n";
        }

        return files.write_file("generated:/assets/rooms/warehouse.wgregion", std::as_bytes(Span<const char>(text)));
    }

    [[nodiscard]] Status cook(io::FileSystem& files, cooking::ContentCookResult& out_result) {
        scene_tools::ComponentRegistry components;
        WG_TRY(add_components(components));
        const scene_tools::SceneTypes    scene_types(components);
        asset_tools::AssetTypeRegistry   types;
        asset_tools::ImporterRegistry    importers;
        cooking::ProcessorRegistry       processors;
        serialization_tools::Diagnostics diagnostics;
        if (!scene_types.add_to(types, processors, diagnostics)) {
            return StatusCode::InvalidArgument;
        }

        jobs::JobSystem     workers;
        jobs::JobSystemDesc desc;
        desc.worker_mode       = jobs::WorkerMode::Shared;
        desc.allow_blocking_io = true;
        WG_TRY(workers.initialize(desc));
        asset_tools::ProblemList problems;
        const bool               is_ok = cooking::cook_content(
            {.files         = files,
             .jobs          = workers,
             .types         = types,
             .importers     = importers,
             .processors    = processors,
             .content_roots = {"project", "generated"},
             .roots_file    = "game.wgroots",
             .target        = "sample"},
            out_result,
            problems
        );
        for (const serialization_tools::Diagnostics& problem : problems) {
            std::printf("%s\n", problem.to_string().c_str());
        }

        return is_ok ? StatusCode::Ok : StatusCode::CorruptData;
    }

    /** @brief The order of these systems is in `runtime/worlds/streaming.yaml`. */
    void register_systems(ecs::Registry& registry) {
        simulation::register_types(registry);
        registry.add_component<Walker>({.companions = {ecs::component<simulation::DrawTransform>()}});
        registry.add_component<Lamp>();
        registry.add_component<Door>();
        registry.add_component<Spawner>();
        registry.add_component<Crate>();
        registry.add_world_data<Shared>();
        registry.add("walk"_sid, &walk, {.parallel = ecs::Parallel::Single});
        registry.add("open_doors"_sid, &open_doors);
        registry.add("drop_crates"_sid, &drop_crates);
        registry.add("follow_lamp"_sid, &follow_lamp, {.parallel = ecs::Parallel::Single});
    }

    /** @brief Times of the main thread while the warehouse comes and goes. */
    struct Measurement {
        f64 longest_step = 0.0;
        f64 adding       = 0.0;
        f64 unloading    = 0.0;
        u32 steps        = 0;
    };

    /** @brief Walk past all doors. Return NotFound if a region did not follow. */
    [[nodiscard]] Status walk_through(runtime::Runtime& runtime, di::ServiceContainer& services) {
        const Result<world::WorldHandle> handle = runtime.create_world(
            "streaming"_sid,
            {.scene = services.get<asset::AssetSystem>().find("hospital"_sid), .max_entities = MAX_ENTITIES}
        );
        if (!handle) {
            return handle.status();
        }

        world::World& hospital                       = services.get<world::WorldManager>().get(handle.value());
        RegionState   states[std::size(REGIONS)]     = {};
        bool          was_active[std::size(REGIONS)] = {};
        Measurement   measurement;
        bool          is_done = false;
        for (u32 frame = 0; frame < MAX_FRAMES && !is_done; ++frame) {
            const auto begin = platform::Clock::now();
            WG_TRY(runtime.execute_frame(FRAME_TIME));
            const f64 time     = platform::to_seconds(runtime.get_job_stats("update_worlds"_sid).run_time) * 1000.0;
            const f32 position = hospital.get_entities().get_data<Shared>().camera_position;
            const f32 distance = hospital.get_entities().get_data<Shared>().visitor_position - position;
            if (hospital.get_status() == world::WorldStatus::Ready && std::abs(distance) > MAX_DISTANCE) {
                std::printf("The lamp is %.2f m away from the visitor\n", static_cast<f64>(distance));
                return StatusCode::NotFound;
            }

            for (usize i = 0; i < std::size(REGIONS); ++i) {
                const RegionState state = hospital.get_region_state(REGIONS[i]);
                if (i == WAREHOUSE
                    && (state == RegionState::Activating || (state == RegionState::Active && !was_active[i]))) {
                    measurement.adding += time;
                    measurement.longest_step = (std::max)(measurement.longest_step, time);
                    ++measurement.steps;
                } else if (i == WAREHOUSE && states[i] == RegionState::Active && state != RegionState::Active) {
                    measurement.unloading = time;
                }

                if (state != states[i]) {
                    constexpr const char* NAMES[] = {"lobby", "storage", "warehouse"};
                    std::printf(
                        "x = %5.1f  %-9s %.10s  %u entities\n",
                        static_cast<f64>(position),
                        NAMES[i],
                        STATE_NAMES + static_cast<usize>(state) * 10,
                        hospital.get_entities().get_entity_count()
                    );
                    states[i] = state;
                }

                was_active[i] = was_active[i] || state == RegionState::Active;
                if (state == RegionState::Failed) {
                    char             buffer[256];
                    const StringView cause = hospital.format_failure(REGIONS[i], buffer);
                    std::printf("%.*s\n", static_cast<int>(cause.size()), cause.data());
                    return StatusCode::CorruptData;
                }
            }

            is_done =
                position > END_OF_WALK && states[1] == RegionState::Unloaded && states[2] == RegionState::Unloaded;
            platform::sleep_until(begin + FRAME_TIME);
        }

        std::printf(
            "Warehouse: added in %u frames, %.2f ms in total, at most %.2f ms per frame, unloaded in %.2f ms\n",
            measurement.steps,
            measurement.adding,
            measurement.longest_step,
            measurement.unloading
        );
        runtime.destroy_world(handle.value());
        return is_done && std::ranges::all_of(was_active, [](bool value) { return value; }) ? StatusCode::Ok
                                                                                            : StatusCode::NotFound;
    }

    [[nodiscard]] Status run(const std::string& project, u32 entity_count, Allocator& allocator) {
        io::FileSystem files;
        WG_TRY(files.initialize({.max_files = 64}));
        WG_TRY(files.add_root({.name = "project", .folder = project, .access = io::RootAccess::ReadWrite}));
        WG_TRY(files.add_root(
            {.name              = "generated",
             .folder            = project + "/.wmoge/generated",
             .access            = io::RootAccess::ReadWrite,
             .create_if_missing = true}
        ));
        char                     buffer[io::MAX_PATH_SIZE + 1];
        const Result<StringView> executable = platform::get_known_path(platform::KnownFolder::Executable, buffer);
        WG_TRY(executable.status());
        WG_TRY(files.add_root({.name = "engine", .folder = executable.value()}));
        WG_TRY(write_warehouse(files, entity_count));

        const auto                 begin = platform::Clock::now();
        cooking::ContentCookResult content;
        WG_TRY(cook(files, content));
        std::printf("Content is ready after %.0f ms\n", get_milliseconds(begin));

        serialization_tools::Diagnostics diagnostics;
        ddc::CacheSource                 source;
        if (!source.open(content.assets.entries, content.names, diagnostics)) {
            std::printf("%s\n", diagnostics.to_string().c_str());
            return StatusCode::CorruptData;
        }

        const schema::Type*  storage[64] = {};
        schema::TypeRegistry types(storage);
        WG_TRY(schema::register_world(types));
        WG_TRY(schema::register_streaming(types));
        WG_TRY(schema::register_runtime(types));
        types.freeze();
        config::Settings settings(allocator);
        WG_TRY(settings.initialize(types));

        io::AsyncIo async_io(files);
        WG_TRY(async_io.initialize({}));
        di::ServiceRegistry services(allocator);
        WG_TRY(services.initialize({}));
        services.bind<Allocator>().to_instance(allocator);
        services.bind<io::FileSystem>().to_instance(files);
        services.bind<io::AsyncIo>().to_instance(async_io);
        services.bind<schema::TypeRegistry>().to_instance(types);
        config::register_services(services, settings, {});
        jobs::register_services(services, {});
        ecs::register_services(services);
        world::register_services(services, {.max_entities_per_frame = 4'096}, {});
        asset::register_services(services, {.source = &source});
        constexpr StringView       WORLDS[] = {"streaming"};
        project::YamlRuntimeLoader loader;
        runtime::register_services(
            services,
            {.loader = &loader, .files = {.frame = "runtime/frame_headless.yaml", .worlds = WORLDS}, .log_lists = true}
        );
        services.require<runtime::Runtime>();
        services.require<world::WorldManager>();
        services.require<asset::AssetSystem>();
        services.require<ecs::Registry>();

        di::ServiceContainer container(allocator);
        di::ServiceLifecycle lifecycle(allocator);
        WG_TRY(container.construct(services));
        WG_TRY(lifecycle.initialize(services, container));
        register_systems(container.get<ecs::Registry>());
        auto& runtime = container.get<runtime::Runtime>();
        WG_TRY(runtime.start(container));
        return walk_through(runtime, container);
    }

} // namespace

/** Walks through a hospital without a window. Rooms load before their door opens and unload behind the visitor. */
int main(int argc, char** argv) {
    std::string project;
    u32         entity_count = 20'000;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string option = argv[i];
        if (option == "--project") {
            project = std::filesystem::absolute(argv[i + 1]).string();
        } else if (option == "--entities") {
            entity_count = static_cast<u32>(std::strtoul(argv[i + 1], nullptr, 10));
        }
    }

    if (project.empty() || !entity_count || entity_count > MAX_ENTITIES / 2) {
        std::printf("usage: wmoge_sample_streaming --project samples/streaming [--entities N]\n");
        return 2;
    }

    const u64       sequence = memory::get_allocation_sequence();
    SystemAllocator allocator(0);
    ConsoleSink     sink;
    if (!log::initialize({allocator, sink})) {
        return 1;
    }

    const Status status = run(project, entity_count, allocator);
    log::shutdown();
    const usize leaks = memory::report_leaks_since(sequence);
    std::printf("%s, %zu leaks\n", status ? "Finished" : "Failed", leaks);
    return status && !leaks ? 0 : 1;
}
