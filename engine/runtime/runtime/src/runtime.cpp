// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/debug_ui/debug_menu.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/runtime/runtime.hpp>
#include <wmoge/runtime/simulation_settings.generated.hpp>
#include <wmoge/runtime/world_graph.hpp>
#include <wmoge/world/world_systems.hpp>

#include <algorithm>
#include <memory>
#include <utility>

namespace wmoge::runtime {

    namespace {

        template<typename T, typename... Args>
        [[nodiscard]] T* create(Allocator& allocator, AllocationMeta meta, Args&&... args) noexcept {
            void* const memory = allocator.allocate(sizeof(T), alignof(T), meta);
            return std::construct_at(static_cast<T*>(memory), std::forward<Args>(args)...);
        }

        template<typename T>
        void destroy(Allocator& allocator, T* object) noexcept {
            std::destroy_at(object);
            allocator.deallocate(object);
        }

    } // namespace

    struct Runtime::Kind {
        Kind(StringId kind, ecs::WorldDefinition&& lists, Allocator& allocator) noexcept
            : name(kind),
              definition(std::move(lists)),
              graph(allocator) {}

        StringId             name;
        ecs::WorldDefinition definition;
        WorldGraph           graph;
        bool                 runs_inactive = false; ///< Some systems of `frame` run in inactive worlds.
    };

    struct Runtime::RunningWorld {
        RunningWorld(
            world::WorldHandle world_handle,
            const Kind&        world_kind,
            world::World&      owner,
            Allocator&         allocator
        ) noexcept
            : handle(world_handle),
              kind(world_kind),
              world(owner),
              systems(allocator) {}

        world::WorldHandle handle;
        const Kind&        kind;
        world::World&      world;
        WorldGraphInstance systems;
        bool               is_active = true;
    };

    Runtime::Runtime(
        Allocator&              allocator,
        io::FileSystem&         files,
        const config::Settings& settings,
        ecs::Registry&          systems,
        jobs::JobRegistry&      frame_jobs,
        jobs::JobSystem&        jobs,
        asset::AssetSystem&     assets,
        world::WorldManager&    worlds
#if WG_ENABLE_NON_RETAIL
        ,
        debug_ui::DebugMenu* debug_menu
#endif
    ) noexcept
        : m_allocator(allocator),
          m_files(files),
          m_settings(settings),
          m_systems(systems),
          m_frame_jobs(frame_jobs),
          m_jobs(jobs),
          m_assets(assets),
          m_worlds(worlds),
          m_frame(allocator),
          m_kinds(allocator),
          m_running(allocator),
          m_runs{
              Array<jobs::SubgraphRun>(allocator),
              Array<jobs::SubgraphRun>(allocator),
              Array<jobs::SubgraphRun>(allocator)
          }
#if WG_ENABLE_NON_RETAIL
          ,
          m_debug_menu(debug_menu),
          m_job_times(allocator)
#endif
    {
    }

    Status Runtime::initialize(const RuntimeDesc& desc) noexcept {
        if (!desc.loader) {
            return StatusCode::InvalidArgument;
        }

        m_desc = desc;
        world::register_types(m_systems);
        m_systems.add_world_data<debug_draw::DebugDraw>();

        const auto get_list = [](void* data) noexcept -> Span<const jobs::SubgraphRun> {
            return static_cast<const Array<jobs::SubgraphRun>*>(data)->as_span();
        };
        const auto begin  = [](jobs::JobContext&, void* data) noexcept { static_cast<Runtime*>(data)->begin_frame(); };
        const auto worlds = [](jobs::JobContext&, void* data) noexcept {
            static_cast<world::WorldManager*>(data)->update();
        };
        const auto assets = [](jobs::JobContext&, void* data) noexcept {
            static_cast<asset::AssetSystem*>(data)->update();
        };
        const auto end = [](jobs::JobContext&, void* data) noexcept {
            WG_PROFILE_VALUE("dropped milliseconds", static_cast<Runtime*>(data)->m_dropped_time * 1000.0);
            static_cast<void>(data);
        };
        WG_TRY(m_frame_jobs.add_main_thread("begin_frame"_sid, begin, {.data = this}));
        WG_TRY(m_frame_jobs.add_main_thread("update_worlds"_sid, worlds, {.data = &m_worlds}));
        WG_TRY(m_frame_jobs.add_main_thread("update_assets"_sid, assets, {.data = &m_assets}));
        WG_TRY(m_frame_jobs.add_subgraph("simulate_logic"_sid, get_list, {.data = &get_runs(ecs::ListKind::Logic)}));
        WG_TRY(m_frame_jobs.add_subgraph("simulate_ticks"_sid, get_list, {.data = &get_runs(ecs::ListKind::Tick)}));
        WG_TRY(m_frame_jobs.add_subgraph("simulate_frame"_sid, get_list, {.data = &get_runs(ecs::ListKind::Frame)}));
        return m_frame_jobs.add_main_thread("end_frame"_sid, end, {.data = this});
    }

    void Runtime::shutdown() noexcept {
        for (RunningWorld* const running : m_running) {
            const world::WorldHandle handle = running->handle;
            destroy(m_allocator, running);
            m_worlds.destroy(handle);
        }

        m_running.release();
        release();
        for (Array<jobs::SubgraphRun>& runs : m_runs) {
            runs.release();
        }

#if WG_ENABLE_NON_RETAIL
        m_job_times.release();
#endif
    }

    void Runtime::release() noexcept {
        for (Kind* const kind : m_kinds) {
            destroy(m_allocator, kind);
        }

        m_kinds.release();
    }

    Status Runtime::start(const di::ServiceContainer& services) noexcept {
        WG_VERIFY(!m_services && m_desc.loader, "Start the runtime once, after its initialization");
        m_services                        = &services;
        const Result<RuntimeFiles> files  = m_desc.loader->load(m_files, m_allocator, m_desc.files);
        const Status               status = files ? compile(files.value()) : files.status();
        m_desc.loader->release();
        WG_TRY(status);

        m_ticks.length = 1.0 / m_settings.get<SimulationSettings>().tick_rate;
        WG_TRY(m_frame.initialize(*m_graph));
        m_is_started = true;
        return StatusCode::Ok;
    }

    Status Runtime::compile(const RuntimeFiles& files) noexcept {
        if (m_desc.log_lists) {
            log_lists(files);
        }

        // Continue after errors to report all of them.
        bool is_valid = !files.has_errors;
        if (!files.frame.nodes.empty()) {
            Result<jobs::JobGraph> graph = jobs::compile(m_frame_jobs, files.frame);
            if (graph) {
                m_graph.emplace(std::move(graph).value());
#if WG_ENABLE_NON_RETAIL
                m_job_times.reserve(files.frame.nodes.size(), WG_ALLOC_META("times of frame jobs"));
                for (const jobs::JobNodeDesc& node : files.frame.nodes) {
                    FrameJobTimes& times = m_job_times.emplace_back();
                    times.name.assign(node.name.substr(0, times.name.capacity()));
                    times.id = StringId::from_string(node.name);
                }
#endif
            } else {
                is_valid = false;
            }
        } else if (!files.has_errors) {
            WG_LOG_ERROR(LOG_RUNTIME, "The frame '{}' has no jobs", files.frame.name);
            is_valid = false;
        }

        m_kinds.reserve(files.worlds.size(), WG_ALLOC_META("kinds of worlds"));
        for (const ecs::WorldDefinitionDesc& world : files.worlds) {
            Result<ecs::WorldDefinition> definition = ecs::create_definition(m_systems, world);
            if (!definition) {
                is_valid = false;
                continue;
            }

            m_kinds.push_back(
                create<Kind>(
                    m_allocator,
                    WG_ALLOC_META("kind of world"),
                    StringId::from_string(world.name),
                    std::move(definition).value(),
                    m_allocator
                )
            );
            Kind& kind = *m_kinds.back();
            WG_TRY(kind.graph.initialize(kind.definition));
            for (u32 i = 0; i < kind.definition.size(ecs::ListKind::Frame); ++i) {
                kind.runs_inactive |= kind.definition.get_node(ecs::ListKind::Frame, i).runs_inactive;
            }
        }

        return is_valid ? StatusCode::Ok : StatusCode::InvalidArgument;
    }

    void Runtime::log_lists([[maybe_unused]] const RuntimeFiles& files) const noexcept {
#if WG_ENABLE_NON_RETAIL
        for (const ecs::WorldDefinitionDesc& world : files.worlds) {
            const auto log_list = [&](StringView list, Span<const ecs::SystemEntry> entries) {
                for (usize i = 0; i < entries.size(); ++i) {
                    WG_LOG_INFO(LOG_RUNTIME, "World '{}', {}[{}]: {}", world.name, list, i, entries[i].name);
                }
            };
            log_list("logic", world.logic);
            log_list("tick", world.tick);
            log_list("frame", world.frame);
        }
#endif
    }

    Result<world::WorldHandle> Runtime::create_world(StringId kind, const RuntimeWorldDesc& desc) noexcept {
        WG_VERIFY(m_is_started, "Start the runtime before creating worlds");
        for (const Kind* const candidate : m_kinds) {
            if (candidate->name != kind) {
                continue;
            }

            const AllocationMeta meta = WG_ALLOC_META("running worlds");
            WG_TRY(m_running.try_reserve(m_running.size() + 1, meta));
            for (Array<jobs::SubgraphRun>& runs : m_runs) {
                WG_TRY(runs.try_reserve(m_running.size() + 1, meta));
            }

            const Result<world::WorldHandle> handle = m_worlds.create(
                {.definition = candidate->definition, .scene = desc.scene, .max_entities = desc.max_entities}
            );
            WG_TRY(handle.status());
            world::World& world = m_worlds.get(handle.value());
            auto* const   running =
                create<RunningWorld>(m_allocator, meta, handle.value(), *candidate, world, m_allocator);
            auto&  draw   = world.get_entities().get_data<debug_draw::DebugDraw>();
            Status status = running->systems.initialize(candidate->graph, world.get_entities(), &draw);
#if WG_ENABLE_NON_RETAIL
            if (status && desc.has_debug_draw) {
                status = draw.reserve();
            }
#endif
            if (!status) {
                destroy(m_allocator, running);
                m_worlds.destroy(handle.value());
                return status;
            }

            m_running.push_back(running);
            return handle;
        }

        return Status(StatusCode::NotFound);
    }

    void Runtime::destroy_world(world::WorldHandle world) noexcept {
        RunningWorld* const running = &get(world);
        for (usize i = 0; i < m_running.size(); ++i) {
            if (m_running[i] == running) {
                m_running.remove_swap(i);
                break;
            }
        }

        // The next frame fills these lists again.
        for (Array<jobs::SubgraphRun>& runs : m_runs) {
            runs.clear();
        }

        destroy(m_allocator, running);
        m_worlds.destroy(world);
    }

    void Runtime::set_active(world::WorldHandle world, bool is_active) noexcept {
        get(world).is_active = is_active;
    }

    Runtime::RunningWorld& Runtime::get(world::WorldHandle world) const noexcept {
        for (RunningWorld* const running : m_running) {
            if (running->handle == world) {
                return *running;
            }
        }

        WG_UNREACHABLE("The world does not exist or was not created by the runtime");
    }

    Status Runtime::execute_frame(platform::Duration real_time) noexcept {
        WG_PROFILE_SCOPE("execute frame");
        WG_VERIFY(m_is_started, "Start the runtime before the first frame");
        m_real_seconds = platform::to_seconds(real_time);
        m_jobs.execute(m_frame);
#if WG_ENABLE_NON_RETAIL
        if (m_debug_menu && !m_debug_menu->get_quads().empty()) {
            for (FrameJobTimes& times : m_job_times) {
                times.stats = m_frame.get_node_stats(times.id);
            }
        }
#endif
        return StatusCode::Ok;
    }

    void Runtime::begin_frame() noexcept {
#if WG_ENABLE_NON_RETAIL
        // Shapes of panels last until here. Paused worlds and those without systems need this too.
        for (RunningWorld* const running : m_running) {
            running->world.get_entities().get_data<debug_draw::DebugDraw>().begin_frame(
                running->world.get_clock().get_time()
            );
        }

        // Panels change values, so they run before anything else reads them.
        if (m_debug_menu) {
            m_debug_menu->update(static_cast<f32>(m_real_seconds));
        }
#endif

        m_dropped_time        = 0.0;
        m_ticks.max_per_frame = m_settings.get<SimulationSettings>().max_ticks_per_frame;
        for (Array<jobs::SubgraphRun>& runs : m_runs) {
            runs.clear();
        }

        for (RunningWorld* const running : m_running) {
            if (running->is_active) {
                begin_world(*running);
            } else {
                begin_inactive_world(*running);
            }
        }
    }

    void Runtime::begin_inactive_world(RunningWorld& running) noexcept {
        if (!running.kind.runs_inactive) {
            return;
        }

        // Its time stands still. Some systems still report removed objects, so that regions can unload.
        jobs::JobGraphInstance* const instance = running.systems.prepare(
            ecs::ListKind::Frame,
            {.tick = running.world.get_clock().get_tick_count(), .services = m_services, .is_active = false}
        );
        get_runs(ecs::ListKind::Frame).push_back({.instance = instance, .repeat_count = 1});
    }

    void Runtime::begin_world(RunningWorld& running) noexcept {
        // Time stands still until the scene is complete, so nothing falls through a missing floor.
        world::WorldClock&     clock    = running.world.get_clock();
        const bool             is_ready = running.world.get_status() == world::WorldStatus::Ready;
        const world::WorldStep step     = clock.advance(is_ready ? m_real_seconds : 0.0, m_ticks);
        m_dropped_time += static_cast<f64>(step.dropped_time);
        running.world.get_entities().get_data<world::WorldTime>() = {
            .time            = clock.get_time(),
            .real_delta_time = static_cast<f32>(m_real_seconds),
            .tick_fraction   = static_cast<f32>((std::min)(clock.get_remaining_time() / m_ticks.length, 1.0)),
        };

        const auto add = [&](ecs::ListKind list, u32 count, f32 delta_time, u64 tick) {
            jobs::JobGraphInstance* const instance =
                count ? running.systems.prepare(list, {.delta_time = delta_time, .tick = tick, .services = m_services})
                      : nullptr;
            if (instance) {
                get_runs(list).push_back({.instance = instance, .repeat_count = count});
            }
        };
        const bool is_running = is_ready && !clock.is_paused();
        add(ecs::ListKind::Logic, is_running ? 1 : 0, step.delta_time, step.first_tick);
        add(ecs::ListKind::Tick, step.tick_count, static_cast<f32>(m_ticks.length), step.first_tick);
        add(ecs::ListKind::Frame, 1, step.delta_time, step.first_tick + step.tick_count);
    }

} // namespace wmoge::runtime
