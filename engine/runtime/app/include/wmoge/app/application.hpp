// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/app/application_context.hpp>
#include <wmoge/app/project.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge {

    namespace di {
        class ServiceContainer;
        class ServiceRegistry;
    } // namespace di

    namespace schema {
        class TypeRegistry;
    } // namespace schema

} // namespace wmoge

namespace wmoge::app {

    enum class Step : u8 {
        Continue,
        Exit,
    };

    /**
     * @brief What a program implements. Games, the editor, tools and samples use the same interface.
     *
     * All functions run on the main thread in the order of their declaration. A failure ends the program.
     */
    class Application {
    public:
        virtual ~Application() = default;

        /** @brief Add the schema types of the modules in use. */
        virtual Status register_types(schema::TypeRegistry& types) = 0;

        /** @brief Add the services of the modules in use and require those that `start` needs. */
        virtual Status register_services(ApplicationContext& context, di::ServiceRegistry& services) = 0;

        /** @brief Create windows, worlds and everything else that the steps need. */
        virtual Status start(ApplicationContext& context, di::ServiceContainer& services) = 0;

        /** @brief Run one frame, or all work of a tool. Return an error only if the program cannot continue. */
        virtual Result<Step> step() = 0;

        /** @brief Save what must not be lost after a failed step. Handle errors inside and do not use the GPU. */
        virtual void save_critical_data([[maybe_unused]] Status reason) {}

        /** @brief Release everything created by `start`, which may have failed halfway. */
        virtual void stop() = 0;
    };

    /** @brief Startup parameters. All views are borrowed while the program runs. */
    struct ApplicationDesc {
        StringView     name;             ///< Name of the program in its log files. Must be a valid file name.
        ProjectInfo    project{};        ///< Used without a loader. The program name replaces an empty name.
        ProjectLoader* loader = nullptr; ///< Reads the project from the folder after `--project`.
        StringView     user_folder;      ///< Absolute folder that replaces the user folders of the OS, e.g. in tests.
    };

    /**
     * @brief Start the program, run its steps and shut it down.
     *
     * Call on the main thread. The program must not initialize logging or install a crash handler itself.
     * @return Exit code of the process, which is 0 for success and 1 for any error.
     */
    [[nodiscard]] WG_ENGINE_API int
    run(Application& application, const ApplicationDesc& desc, int argc, const char* const* argv);

} // namespace wmoge::app
