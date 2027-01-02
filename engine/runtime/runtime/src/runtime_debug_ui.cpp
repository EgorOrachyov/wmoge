// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/runtime/runtime_services.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/config/config_services.hpp>
    #include <wmoge/config/player_file.hpp>
    #include <wmoge/config/settings.hpp>
    #include <wmoge/core/memory/allocation_stats.hpp>
    #include <wmoge/core/memory/memory_domain.hpp>
    #include <wmoge/debug_draw/debug_draw.hpp>
    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/debug_ui/debug_ui_services.hpp>
    #include <wmoge/di/core_services.hpp>
    #include <wmoge/di/service_registry.hpp>
    #include <wmoge/io/async_io.hpp>
    #include <wmoge/io/io_services.hpp>
    #include <wmoge/jobs/job_system.hpp>
    #include <wmoge/jobs/jobs_services.hpp>
    #include <wmoge/runtime/runtime.hpp>
    #include <wmoge/world/world_manager.hpp>
    #include <wmoge/world/world_services.hpp>

    #include <algorithm>
    #include <cstring>

namespace wmoge::runtime {

    namespace {

        [[nodiscard]] f64 to_mebibytes(u64 size) noexcept {
            return static_cast<f64>(size) / (1024.0 * 1024.0);
        }

        [[nodiscard]] f64 to_milliseconds(platform::Duration time) noexcept {
            return platform::to_seconds(time) * 1'000.0;
        }

    } // namespace

    /** @brief Changes live settings and exports them together with the tweakables. */
    class SettingsDebugUi {
    public:
        SettingsDebugUi(
            debug_ui::DebugMenu& menu,
            config::Settings&    settings,
            io::AsyncIo&         async_io,
            Allocator&           allocator
        ) noexcept
            : m_menu(menu),
              m_settings(settings),
              m_file(async_io, allocator) {}

        Status initialize() noexcept {
            const Status status = m_file.initialize({
                .path     = PATH,
                .max_size = m_settings.get_max_live_text_size() + MAX_TWEAKABLES_SIZE,
                .owner    = this,
                .format   = &format,
            });
            return status ? m_menu.add_panel("Settings", *this) : status;
        }

        void shutdown() noexcept {
            m_menu.remove_panels(*this);
            m_file.shutdown();
        }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            m_file.update();
            if (panel.button("Export changes")) {
                m_file.save();
                m_was_exported = true;
            }

            if (m_was_exported) {
                const bool is_ok = m_file.get_save_status().is_ok();
                panel.text("{} {}", m_file.is_saving() ? "Writing" : is_ok ? "Written to" : "Cannot write", PATH);
            }

            for (usize i = 0; i < m_settings.get_section_count(); ++i) {
                const schema::SettingsTable& section = m_settings.get_section(i);
                panel.heading(section.section);
                for (const schema::Setting& field : section.fields) {
                    draw_setting(panel, i, field);
                }
            }
        }

    private:
        static constexpr StringView PATH                = "user:/live_changes.cfg";
        static constexpr usize      MAX_TWEAKABLES_SIZE = 64 * 1024;

        [[nodiscard]] static StringView format(const void* owner, Span<char> buffer) noexcept {
            const auto&      self       = *static_cast<const SettingsDebugUi*>(owner);
            const StringView settings   = self.m_settings.format_live_changes(buffer);
            const StringView tweakables = self.m_menu.format_changed_tweakables(buffer.subspan(settings.size()));
            return {buffer.data(), settings.size() + tweakables.size()};
        }

        void draw_setting(debug_ui::DebugPanel& panel, usize section, const schema::Setting& field) noexcept {
            FixedString<127> label((field.caption.empty() ? field.name : field.caption).substr(0, 127));
            if (!field.unit.empty() && label.size() + field.unit.size() + 2 <= label.capacity()) {
                label.append(", ");
                label.append(field.unit);
            }

            char             buffer[MAX_VALUE_SIZE];
            const bool       is_short = field.capacity < sizeof(buffer);
            const StringView text     = is_short ? m_settings.format_value(section, field, buffer) : "(long text)";
            if (!field.live) {
                panel.value(label, text);
                return;
            }

            const void* const value = m_settings.get_value(section, field);
            if (field.type == "bool") {
                bool is_on = *static_cast<const bool*>(value);
                if (panel.checkbox(label, is_on)) {
                    static_cast<void>(m_settings.change_live(section, field, is_on ? "true" : "false"));
                }
            } else if (!field.values.empty()) {
                const auto current = std::ranges::find(field.values, text, &schema::EnumValue::name);
                u32        index   = static_cast<u32>(current - field.values.begin());
                if (panel.select(label, index, static_cast<u32>(field.values.size()), [&](u32 i) {
                        return field.values[i].name;
                    })) {
                    static_cast<void>(m_settings.change_live(section, field, field.values[index].name));
                }
            } else {
                draw_number<i8, i16, i32, i64, u8, u16, u32, u64, f32, f64>(panel, label, section, field, value);
            }
        }

        template<typename... T>
        void draw_number(
            debug_ui::DebugPanel&  panel,
            StringView             label,
            usize                  section,
            const schema::Setting& field,
            const void*            value
        ) noexcept {
            constexpr StringView NAMES[] = {"i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "f32", "f64"};
            static_assert(std::size(NAMES) == sizeof...(T));
            const StringView* name = NAMES;
            static_cast<void>(
                ((field.type == *name++ ? (draw_typed_number<T>(panel, label, section, field, value), true) : false)
                 || ...)
            );
        }

        template<typename T>
        void draw_typed_number(
            debug_ui::DebugPanel&  panel,
            StringView             label,
            usize                  section,
            const schema::Setting& field,
            const void*            value
        ) noexcept {
            T number{};
            T minimum{};
            T maximum{};
            std::memcpy(&number, value, sizeof(T));
            config::Settings::get_limits(field, &minimum, &maximum);
            if (panel.slider(label, number, minimum, maximum)) {
                char buffer[48];
                static_cast<void>(m_settings.change_live(section, field, format_to(buffer, "{}", number)));
            }
        }

    private:
        static constexpr usize MAX_VALUE_SIZE = 256;

        debug_ui::DebugMenu& m_menu;
        config::Settings&    m_settings;
        config::PlayerFile   m_file;
        bool                 m_was_exported = false;
    };

    /** @brief Shows how long frames and their jobs take. */
    class FrameDebugUi {
    public:
        FrameDebugUi(debug_ui::DebugMenu& menu, const Runtime& runtime) noexcept
            : m_menu(menu),
              m_runtime(runtime) {}

        Status initialize() noexcept { return m_menu.add_panel("Frame", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            const f64 time               = m_runtime.get_frame_time() * 1'000.0;
            m_times[m_count++ % HISTORY] = time;
            const usize count            = std::min(m_count, HISTORY);
            f64         sum              = 0.0;
            f64         longest          = 0.0;
            for (usize i = 0; i < count; ++i) {
                sum += m_times[i];
                longest = std::max(longest, m_times[i]);
            }

            const f64 average = sum / static_cast<f64>(count);
            panel.value("Frame", "{:.2f} ms", time);
            panel.value("Average", "{:.2f} ms, {:.0f} per second", average, average > 0.0 ? 1'000.0 / average : 0.0);
            panel.value("Longest", "{:.2f} ms", longest);
            panel.heading("Jobs, sum of all workers");
            for (const FrameJobTimes& job : m_runtime.get_frame_job_times()) {
                panel.value(job.name, "{:.3f} ms", to_milliseconds(job.stats.run_time));
            }
        }

    private:
        static constexpr usize HISTORY = 120; ///< Frames in which the panel was visible.

        debug_ui::DebugMenu& m_menu;
        const Runtime&       m_runtime;
        f64                  m_times[HISTORY]{};
        usize                m_count = 0;
    };

    class JobsDebugUi {
    public:
        JobsDebugUi(debug_ui::DebugMenu& menu, const jobs::JobSystem& jobs) noexcept
            : m_menu(menu),
              m_jobs(jobs) {}

        Status initialize() noexcept { return m_menu.add_panel("Jobs", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            const jobs::JobSystemStats stats = m_jobs.get_stats();
            panel.value("Frame workers busy", "{:.0f}%", stats.frame_utilization * 100.0);
            panel.value("Background workers busy", "{:.0f}%", stats.background_utilization * 100.0);
            draw_work(panel, "Main thread", stats.main_thread);
            draw_work(panel, "Frame jobs", stats.frame);
            draw_work(panel, "Background tasks", stats.background);
        }

    private:
        static void draw_work(debug_ui::DebugPanel& panel, StringView name, const jobs::WorkStats& stats) noexcept {
            const f64 count = static_cast<f64>(std::max<u64>(stats.job_count, 1));
            panel.heading(name);
            panel.value("Started", stats.job_count);
            panel.value("Average run", "{:.4f} ms", to_milliseconds(stats.run_time) / count);
            panel.value("Average wait", "{:.4f} ms", to_milliseconds(stats.wait_time) / count);
            panel.value("Longest wait", "{:.4f} ms", to_milliseconds(stats.max_wait_time));
            panel.value("Waiting", "{}, at most {}", stats.queue_depth, stats.max_queue_depth);
        }

    private:
        debug_ui::DebugMenu&   m_menu;
        const jobs::JobSystem& m_jobs;
    };

    class MemoryDebugUi {
    public:
        explicit MemoryDebugUi(debug_ui::DebugMenu& menu) noexcept
            : m_menu(menu) {}

        Status initialize() noexcept { return m_menu.add_panel("Memory", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            const memory::AllocationStats stats = memory::get_stats();
            panel.value("Address space", "{:.1f} MiB", to_mebibytes(stats.virtual_reserved));
            panel.value("Unexpected allocations", stats.unexpected_allocations);
            panel.heading("Domains, including nested ones");
            for (u32 i = 0; i < memory::get_domain_count(); ++i) {
                const auto              id     = static_cast<MemoryDomainId>(i);
                const MemoryDomainStats domain = memory::get_domain_stats(id);
                panel.value(
                    memory::get_domain_name(id),
                    "{:.1f} MiB, peak {:.1f}",
                    to_mebibytes(domain.current_bytes),
                    to_mebibytes(domain.peak_bytes)
                );
            }
        }

    private:
        debug_ui::DebugMenu& m_menu;
    };

    /** @brief Shows all worlds and controls their time. */
    class WorldsDebugUi {
    public:
        WorldsDebugUi(debug_ui::DebugMenu& menu, world::WorldManager& worlds) noexcept
            : m_menu(menu),
              m_worlds(worlds) {}

        Status initialize() noexcept { return m_menu.add_panel("Worlds", *this); }
        void shutdown() noexcept { m_menu.remove_panels(*this); }

        void draw_debug_panel(debug_ui::DebugPanel& panel) noexcept {
            u32 number = 0;
            m_worlds.for_each([&](world::WorldHandle, world::World& world) {
                char               buffer[48];
                const ecs::World&  entities = world.get_entities();
                world::WorldClock& clock    = world.get_clock();
                panel.heading(format_to(buffer, "World {}, {}", ++number, get_status_name(world.get_status())));
                bool is_paused  = clock.is_paused();
                f32  time_scale = clock.get_time_scale();
                if (panel.checkbox("Paused", is_paused)) {
                    clock.set_paused(is_paused);
                }

                if (panel.slider("Speed", time_scale, 0.0f, 10.0f)) {
                    clock.set_time_scale(time_scale);
                }

                panel.value("Time", "{:.2f} s, {} ticks", clock.get_time(), clock.get_tick_count());
                panel.value("Entities", "{} in {} chunks", entities.get_entity_count(), entities.get_chunk_count());
                const auto& draw = entities.get_data<debug_draw::DebugDraw>();
                panel.value("Debug lines", draw.get_lines().size());
                panel.value("Debug shapes", draw.get_shapes().size() + draw.get_texts().size());
                if (draw.get_dropped_count()) {
                    panel.text("{} debug shapes did not fit", draw.get_dropped_count());
                }
            });
            if (!number) {
                panel.text("No worlds");
            }
        }

    private:
        [[nodiscard]] static StringView get_status_name(world::WorldStatus status) noexcept {
            switch (status) {
                case world::WorldStatus::Loading:
                    return "loading";
                case world::WorldStatus::Ready:
                    return "ready";
                case world::WorldStatus::Failed:
                    break;
            }

            return "failed";
        }

    private:
        debug_ui::DebugMenu& m_menu;
        world::WorldManager& m_worlds;
    };

} // namespace wmoge::runtime

namespace wmoge::di {

    template<>
    struct ServiceTraits<runtime::SettingsDebugUi> {
        static constexpr StringView NAME = "runtime.settings_debug_ui";
    };

    template<>
    struct ServiceTraits<runtime::FrameDebugUi> {
        static constexpr StringView NAME = "runtime.frame_debug_ui";
    };

    template<>
    struct ServiceTraits<runtime::JobsDebugUi> {
        static constexpr StringView NAME = "runtime.jobs_debug_ui";
    };

    template<>
    struct ServiceTraits<runtime::MemoryDebugUi> {
        static constexpr StringView NAME = "runtime.memory_debug_ui";
    };

    template<>
    struct ServiceTraits<runtime::WorldsDebugUi> {
        static constexpr StringView NAME = "runtime.worlds_debug_ui";
    };

} // namespace wmoge::di

namespace wmoge::runtime {

    void register_debug_ui(di::ServiceRegistry& registry) {
        using debug_ui::DebugMenu;
        registry.bind<SettingsDebugUi>()
            .to_self()
            .with<DebugMenu, config::Settings, io::AsyncIo, Allocator>()
            .lifecycle();
        registry.bind<FrameDebugUi>().to_self().with<DebugMenu, Runtime>().lifecycle();
        registry.bind<JobsDebugUi>().to_self().with<DebugMenu, jobs::JobSystem>().lifecycle();
        registry.bind<MemoryDebugUi>().to_self().with<DebugMenu>().lifecycle();
        registry.bind<WorldsDebugUi>().to_self().with<DebugMenu, world::WorldManager>().lifecycle();
        registry.require<SettingsDebugUi>();
        registry.require<FrameDebugUi>();
        registry.require<JobsDebugUi>();
        registry.require<MemoryDebugUi>();
        registry.require<WorldsDebugUi>();
    }

} // namespace wmoge::runtime

#endif
