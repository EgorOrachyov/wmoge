// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/runtime/runtime_files.hpp>
#include <wmoge/world/world_clock.hpp>
#include <wmoge/world/world_manager.hpp>

namespace wmoge {

    namespace config {
        class Settings;
    } // namespace config

#if WG_ENABLE_NON_RETAIL
    namespace debug_ui {
        class DebugMenu;
    } // namespace debug_ui
#endif

    namespace di {
        class ServiceContainer;
    } // namespace di

    namespace ecs {
        class Registry;
    } // namespace ecs

    namespace io {
        class FileSystem;
    } // namespace io

} // namespace wmoge

namespace wmoge::runtime {

    /** @brief Startup parameters. The loader and all views must stay valid until `start` returns. */
    struct RuntimeDesc {
        RuntimeLoader*   loader = nullptr; ///< Required.
        RuntimeFileNames files{};
        bool             log_lists = false; ///< Write the final system lists to the log, which Shipping leaves out.
    };

    /** @brief What a new world consists of. */
    struct RuntimeWorldDesc {
        wmoge::Optional<asset::AssetIndex> scene{}; ///< Asset of type Scene. Without one, the world starts empty.
        u32                                max_entities = 65'536;
        bool has_debug_draw = false; ///< Reserve memory for debug_draw::DebugDraw, about 4 MiB. Ignored in Shipping.
    };

#if WG_ENABLE_NON_RETAIL
    /** @brief Timings of a frame job for the debug UI. */
    struct FrameJobTimes {
        FixedString<47>    name;
        StringId           id;
        jobs::JobNodeStats stats;
    };
#endif

    /**
     * @brief Runs the frame graph and the systems of all worlds.
     *
     * Services register their systems in ecs::Registry and their frame jobs in jobs::JobRegistry during initialization.
     * The program then calls `start` once, creates worlds and calls `execute_frame` in every frame.
     *
     * @par Thread safety
     * Use from the main thread between frames.
     */
    class Runtime {
    public:
        WG_ENGINE_API Runtime(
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
        ) noexcept;
        ~Runtime() { shutdown(); }

        Runtime(const Runtime&)            = delete;
        Runtime& operator=(const Runtime&) = delete;

        /** @brief Register the standard frame jobs and the types and systems of `world`. */
        WG_ENGINE_API Status initialize(const RuntimeDesc& desc) noexcept;

        /** @brief Destroy the worlds that this service created. */
        WG_ENGINE_API void shutdown() noexcept;

        /**
         * @brief Read the files, freeze both registries and build all graphs. Call once, after all services are ready.
         *
         * Logs all errors in files, jobs and systems, then returns InvalidArgument. The services are passed on to
         * systems and must outlive this one.
         */
        WG_ENGINE_API Status start(const di::ServiceContainer& services) noexcept;

        /** @brief Create a world of a requested kind and begin to load its scene. Return NotFound for other kinds. */
        [[nodiscard]] WG_ENGINE_API Result<world::WorldHandle>
        create_world(StringId kind, const RuntimeWorldDesc& desc = {}) noexcept;

        /** @brief Destroy a world created by `create_world`. */
        WG_ENGINE_API void destroy_world(world::WorldHandle world) noexcept;

        /**
         * @brief Stop or continue a world and its time. Regions still load and unload. Only systems of `frame` that were
         * registered with `runs_inactive` still run.
         */
        WG_ENGINE_API void set_active(world::WorldHandle world, bool is_active) noexcept;

        /** @brief Run one frame on all workers and return when it is complete. */
        WG_ENGINE_API Status execute_frame(platform::Duration real_time) noexcept;

        /** @brief Return the timings of a job in the last frame. The frame file must contain the job. */
        [[nodiscard]] jobs::JobNodeStats get_job_stats(StringId name) const noexcept {
            return m_frame.get_node_stats(name);
        }

#if WG_ENABLE_NON_RETAIL
        /** @brief Return the times of the previous frame. Panels of the debug UI run while the current one is measured. */
        [[nodiscard]] Span<const FrameJobTimes> get_frame_job_times() const noexcept { return m_job_times.as_span(); }

        /** @brief Return the real time between the last two frames in seconds. */
        [[nodiscard]] f64 get_frame_time() const noexcept { return m_real_seconds; }
#endif

    private:
        struct Kind;
        struct RunningWorld;

        Status compile(const RuntimeFiles& files) noexcept;
        void log_lists(const RuntimeFiles& files) const noexcept;
        void release() noexcept;
        void begin_frame() noexcept;
        void begin_world(RunningWorld& running) noexcept;
        void begin_inactive_world(RunningWorld& running) noexcept;
        [[nodiscard]] RunningWorld& get(world::WorldHandle world) const noexcept;

        [[nodiscard]] Array<jobs::SubgraphRun>& get_runs(ecs::ListKind list) noexcept {
            return m_runs[static_cast<u32>(list)];
        }

    private:
        Allocator&              m_allocator;
        io::FileSystem&         m_files;
        const config::Settings& m_settings;
        ecs::Registry&          m_systems;
        jobs::JobRegistry&      m_frame_jobs;
        jobs::JobSystem&        m_jobs;
        asset::AssetSystem&     m_assets;
        world::WorldManager&    m_worlds;

        RuntimeDesc                     m_desc;
        const di::ServiceContainer*     m_services = nullptr;
        wmoge::Optional<jobs::JobGraph> m_graph;
        jobs::JobGraphInstance          m_frame;
        Array<Kind*>                    m_kinds;
        Array<RunningWorld*>            m_running;
        Array<jobs::SubgraphRun>        m_runs[ecs::detail::LIST_COUNT]; ///< Worlds with a list in this frame.
        world::TickDesc                 m_ticks;
        f64                             m_real_seconds = 0.0; ///< Of the current frame.
        f64                             m_dropped_time = 0.0; ///< Seconds lost by all worlds in this frame.
        bool                            m_is_started   = false;

#if WG_ENABLE_NON_RETAIL
        debug_ui::DebugMenu* m_debug_menu;
        Array<FrameJobTimes> m_job_times;
#endif
    };

} // namespace wmoge::runtime
