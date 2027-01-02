// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/app/application.hpp>

#include "log_internal.hpp"
#include "log_output_internal.hpp"

#include <wmoge/app/app_services.hpp>
#include <wmoge/app/app_settings.generated.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/platform/command_line.hpp>
#include <wmoge/platform/crash_handler.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_manager.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/schema/schema_services.hpp>

#include <cstring>

namespace wmoge::app {

    namespace {

        constexpr usize      MAX_TYPES            = 1024;
        constexpr StringView GAME_SETTINGS_PATH   = "project:/config/game.cfg";
        constexpr StringView PLAYER_SETTINGS_PATH = "user:/settings.cfg";

        using NativePath = FixedString<io::MAX_PATH_SIZE>;

        /** @brief Tests can run several programs in one process, which shares these. */
        [[nodiscard]] Result<MemoryDomainId> prepare_process() noexcept {
            static const Result<MemoryDomainId> domain = [] {
                platform::install_crash_handler();
                return memory::register_domain({.name = "app"});
            }();
            return domain;
        }

        /** @brief Whether a name can be one file or folder on every platform. */
        [[nodiscard]] bool is_file_name(StringView name) noexcept {
            FixedString<io::MAX_PATH_SIZE + 8> path;
            return !name.empty() && name.find('/') == StringView::npos && try_format_to(path, "user:/{}", name)
                   && io::is_valid_path(path);
        }

        [[nodiscard]] bool is_absolute(StringView path) noexcept {
            return path.starts_with('/') || path.starts_with("\\\\") || (path.size() > 1 && path[1] == ':');
        }

        /** @brief Owns all bootstrap objects of one program. */
        class Host {
        public:
            Host(Application& application, const ApplicationDesc& desc, MemoryDomainId domain) noexcept
                : m_application(application),
                  m_desc(desc),
                  m_domain(domain),
                  m_allocator(domain),
                  m_log(m_allocator),
                  m_command_line(m_allocator),
                  m_files(domain),
                  m_plugins(m_allocator),
                  m_types(m_type_storage),
                  m_settings(m_allocator),
                  m_registry(m_allocator),
                  m_container(m_allocator),
                  m_lifecycle(m_allocator),
                  m_plugin_context(m_registry),
                  m_context(m_allocator, m_files, m_settings, m_command_line, m_project) {}

            [[nodiscard]] Status run(int argc, const char* const* argv);

        private:
            /** @brief Order of startup. Shutdown undoes every step that began in reverse. */
            enum class Stage : u8 {
                None,
                Foundation,
                Files,
                Project,
                UserFolders,
                Plugins,
                Types,
                Settings,
                Services,
                Start,
            };

            [[nodiscard]] Status start(int argc, const char* const* argv);
            [[nodiscard]] Status run_steps();
            void stop();

            [[nodiscard]] Status start_foundation(int argc, const char* const* argv);
            [[nodiscard]] Status start_files();
            [[nodiscard]] Status load_project();
            [[nodiscard]] Status add_user_folders();
            [[nodiscard]] Status load_plugins();
            [[nodiscard]] Status register_types();
            [[nodiscard]] Status load_settings();
            [[nodiscard]] Status start_services();

            [[nodiscard]] Status
            add_user_root(StringView name, platform::KnownFolder folder, StringView location) noexcept;
            void apply_settings_file(config::Layer layer, StringView path) noexcept;

        private:
            Application&           m_application;
            const ApplicationDesc& m_desc;
            const MemoryDomainId   m_domain;
            Stage                  m_stage = Stage::None; ///< Last step that began.

            SystemAllocator       m_allocator;
            LogOutput             m_log;
            platform::CommandLine m_command_line;
            NativePath            m_executable_folder;
            io::FileSystem        m_files;
            ProjectInfo           m_project;
            plugin::PluginManager m_plugins;
            const schema::Type*   m_type_storage[MAX_TYPES]{};
            schema::TypeRegistry  m_types;
            config::Settings      m_settings;
            di::ServiceRegistry   m_registry;
            di::ServiceContainer  m_container;
            di::ServiceLifecycle  m_lifecycle;
            plugin::PluginContext m_plugin_context;
            ApplicationContext    m_context;
        };

        Status Host::run(int argc, const char* const* argv) {
            Status status = start(argc, argv);
            if (status) {
                status = run_steps();
            } else {
                WG_LOG_ERROR(LOG_APP, "'{}' could not start: {}", m_desc.name, status);
            }

            stop();
            return status;
        }

        Status Host::start(int argc, const char* const* argv) {
            m_stage = Stage::Foundation;
            WG_TRY(start_foundation(argc, argv));
            m_stage = Stage::Files;
            WG_TRY(start_files());
            m_stage = Stage::Project;
            WG_TRY(load_project());
            m_stage = Stage::UserFolders;
            WG_TRY(add_user_folders());
            m_stage = Stage::Plugins;
            WG_TRY(load_plugins());
            m_stage = Stage::Types;
            WG_TRY(register_types());
            m_stage = Stage::Settings;
            WG_TRY(load_settings());
            m_stage = Stage::Services;
            WG_TRY(start_services());
            m_stage = Stage::Start;
            return m_application.start(m_context, m_container);
        }

        Status Host::run_steps() {
            while (!m_context.is_exit_requested()) {
                const Result<Step> step = m_application.step();
                if (!step) {
                    WG_LOG_ERROR(LOG_APP, "'{}' cannot continue: {}", m_desc.name, step.status());
                    m_application.save_critical_data(step.status());
                    return step.status();
                }

                if (step.value() == Step::Exit) {
                    break;
                }
            }

            return StatusCode::Ok;
        }

        void Host::stop() {
            if (m_stage >= Stage::Start) {
                m_application.stop();
            }

            if (m_stage >= Stage::Services) {
                m_lifecycle.shutdown();
                m_container.destroy();
                m_registry.release();
            }

            if (m_stage >= Stage::UserFolders) {
                m_log.close_file();
            }

            if (m_stage >= Stage::Files) {
                m_files.shutdown();
            }

            m_log.stop();
        }

        Status Host::start_foundation(int argc, const char* const* argv) {
            WG_TRY(m_log.start());
            if (!is_file_name(m_desc.name)) {
                WG_LOG_ERROR(LOG_APP, "The program name '{}' is not a valid file name", m_desc.name);
                return StatusCode::InvalidArgument;
            }

            WG_LOG_INFO(LOG_APP, "Starting '{}', build {}", m_desc.name, WG_BUILD_ID);
            return m_command_line.initialize(argc, argv);
        }

        Status Host::start_files() {
            char                     buffer[io::MAX_PATH_SIZE + 1];
            const Result<StringView> executable = platform::get_known_path(platform::KnownFolder::Executable, buffer);
            WG_TRY(executable.status());
            m_executable_folder.assign(executable.value());

            NativePath                   project   = m_executable_folder;
            const Span<const StringView> arguments = m_command_line.arguments();
            for (usize i = 1; i < arguments.size(); ++i) {
                if (arguments[i] != "--project") {
                    continue;
                }

                if (i + 1 == arguments.size()) {
                    WG_LOG_ERROR(LOG_APP, "'--project' needs a folder");
                    return StatusCode::InvalidArgument;
                }

                const Result<StringView> folder = platform::get_absolute_path(arguments[i + 1], buffer);
                if (!folder) {
                    WG_LOG_ERROR(LOG_APP, "Invalid project folder '{}': {}", arguments[i + 1], folder.status());
                    return folder.status();
                }

                project.assign(folder.value());
                break;
            }

            WG_TRY(m_files.initialize({.memory_domain = m_domain}));
            WG_TRY(m_files.add_root({.name = "engine", .folder = m_executable_folder}));
            return m_files.add_root({.name = "project", .folder = project});
        }

        Status Host::load_project() {
            if (m_desc.loader) {
                const Result<ProjectInfo> project = m_desc.loader->load(m_files);
                WG_TRY(project.status());
                m_project = project.value();
            } else {
                m_project = m_desc.project;
                if (m_project.name.empty()) {
                    m_project.name = m_desc.name;
                }
            }

            // User folders contain the name.
            if (!is_file_name(m_project.name)) {
                WG_LOG_ERROR(LOG_APP, "The project name '{}' is not a valid folder name", m_project.name);
                return StatusCode::InvalidArgument;
            }

            return StatusCode::Ok;
        }

        Status Host::add_user_folders() {
            WG_TRY(add_user_root("user", platform::KnownFolder::UserData, "user"));
            WG_TRY(add_user_root("cache", platform::KnownFolder::UserCache, "cache"));
            m_log.open_file(m_files, m_desc.name);
            return StatusCode::Ok;
        }

        Status Host::add_user_root(StringView name, platform::KnownFolder folder, StringView location) noexcept {
            NativePath path;
            if (m_desc.user_folder.empty()) {
                char                     buffer[io::MAX_PATH_SIZE + 1];
                const Result<StringView> base = platform::get_known_path(folder, buffer);
                WG_TRY(base.status());
                WG_TRY(try_format_to(path, "{}/{}", base.value(), m_project.name));
            } else {
                WG_TRY(try_format_to(path, "{}/{}/{}", m_desc.user_folder, m_project.name, location));
            }

            return m_files.add_root({
                .name              = name,
                .folder            = path,
                .access            = io::RootAccess::ReadWrite,
                .create_if_missing = true,
            });
        }

        Status Host::load_plugins() {
            // Only the views passed to the manager refer to these copies, and it does not keep them.
            Array<plugin::AvailablePlugin> available(m_allocator);
            Array<NativePath>              paths(m_allocator);
            WG_TRY(available.try_reserve(m_project.available.size(), WG_ALLOC_META("available plugins")));
            WG_TRY(paths.try_reserve(m_project.available.size(), WG_ALLOC_META("plugin paths")));
            for (plugin::AvailablePlugin entry : m_project.available) {
                if (!entry.path.empty() && !is_absolute(entry.path)) {
                    NativePath path;
                    WG_TRY(try_format_to(path, "{}/{}", m_executable_folder, entry.path));
                    paths.push_back(path);
                    entry.path = paths.back();
                }

                available.push_back(entry);
            }

            return m_plugins.load({.available = available.as_span(), .selected = m_project.plugins});
        }

        Status Host::register_types() {
            WG_TRY(m_registry.initialize({}));
            WG_TRY(schema::register_app(m_types));
            WG_TRY(m_application.register_types(m_types));
            m_plugin_context.offer(m_types);
            WG_TRY(m_plugins.register_types(m_plugin_context));
            m_types.freeze();
            return StatusCode::Ok;
        }

        Status Host::load_settings() {
            WG_TRY(m_settings.initialize(m_types));
            apply_settings_file(config::Layer::Game, GAME_SETTINGS_PATH);
            apply_settings_file(config::Layer::Player, PLAYER_SETTINGS_PATH);
            m_settings.apply_command_line(m_command_line.arguments());
            return StatusCode::Ok;
        }

        void Host::apply_settings_file(config::Layer layer, StringView path) noexcept {
            // All files are optional. The file system reports failures other than absence.
            const Result<io::FileHandle> file = m_files.open(path);
            if (!file) {
                return;
            }

            const u64   size = m_files.get_size(file.value());
            Array<char> text(m_allocator);
            if (size > config::MAX_SETTINGS_FILE_SIZE) {
                WG_LOG_WARNING(
                    LOG_APP,
                    "Ignored '{}', which is larger than {} bytes",
                    path,
                    config::MAX_SETTINGS_FILE_SIZE
                );
            } else if (text.try_reserve(static_cast<usize>(size), WG_ALLOC_META("settings file"))) {
                text.resize(static_cast<usize>(size));
                if (m_files.read(file.value(), 0, std::as_writable_bytes(text.as_span()))) {
                    m_settings.apply(layer, {text.data(), text.size()}, path);
                }
            }

            m_files.close(file.value());
        }

        Status Host::start_services() {
            m_registry.bind<Allocator>().to_instance(m_allocator);
            m_registry.bind<SystemAllocator>().to_instance(m_allocator);
            m_registry.bind<platform::CommandLine>().to_instance(m_command_line);
            m_registry.bind<schema::TypeRegistry>().to_instance(m_types);
            m_registry.bind<ProjectInfo>().to_instance(m_project);
            m_registry.bind<ApplicationContext>().to_instance(m_context);
            // Constructed only if a service or the application needs them.
            io::register_services(m_registry, m_files, io::AsyncIoDesc{.memory_domain = m_domain});
            config::register_services(m_registry, m_settings, {.memory_domain = m_domain});

            WG_TRY(m_application.register_services(m_context, m_registry));
            m_plugin_context.offer(m_settings);
            WG_TRY(m_plugins.register_services(m_plugin_context));
            WG_TRY(m_container.construct(m_registry));
            WG_TRY(m_lifecycle.initialize(m_registry, m_container));
            m_registry.release();
            return StatusCode::Ok;
        }

    } // namespace

    int run(Application& application, const ApplicationDesc& desc, int argc, const char* const* argv) {
        const u64 sequence = memory::get_allocation_sequence();
        memory::initialize_tracking();
        const Result<MemoryDomainId> domain = prepare_process();
        Status                       status = domain.status();
        if (domain) {
            Host host(application, desc, domain.value());
            status = host.run(argc, argv);
        }

        // Each leak is reported individually.
        static_cast<void>(memory::report_leaks_since(sequence));
        memory::shutdown_tracking();
        return status ? 0 : 1;
    }

} // namespace wmoge::app
