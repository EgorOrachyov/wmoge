// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/system_allocator.hpp>

#include <atomic>

namespace wmoge {

    namespace config {
        class Settings;
    } // namespace config

    namespace io {
        class FileSystem;
    } // namespace io

    namespace platform {
        class CommandLine;
    } // namespace platform

} // namespace wmoge

namespace wmoge::app {

    struct ProjectInfo;

    /** @brief Objects that exist before the services. Services receive the same objects as dependencies. */
    class ApplicationContext {
    public:
        ApplicationContext(
            SystemAllocator&             allocator,
            io::FileSystem&              file_system,
            const config::Settings&      settings,
            const platform::CommandLine& command_line,
            const ProjectInfo&           project
        ) noexcept
            : m_allocator(allocator),
              m_file_system(file_system),
              m_settings(settings),
              m_command_line(command_line),
              m_project(project) {}

        ApplicationContext(const ApplicationContext&)            = delete;
        ApplicationContext& operator=(const ApplicationContext&) = delete;

        [[nodiscard]] SystemAllocator& allocator() const noexcept { return m_allocator; }
        [[nodiscard]] io::FileSystem& file_system() const noexcept { return m_file_system; }
        [[nodiscard]] const config::Settings& settings() const noexcept { return m_settings; }
        [[nodiscard]] const platform::CommandLine& command_line() const noexcept { return m_command_line; }
        [[nodiscard]] const ProjectInfo& project() const noexcept { return m_project; }

        /** @brief End the program after the current step. Call from any thread. */
        void request_exit() noexcept { m_exit_requested.store(true, std::memory_order_relaxed); }

        [[nodiscard]] bool is_exit_requested() const noexcept {
            return m_exit_requested.load(std::memory_order_relaxed);
        }

    private:
        SystemAllocator&             m_allocator;
        io::FileSystem&              m_file_system;
        const config::Settings&      m_settings;
        const platform::CommandLine& m_command_line;
        const ProjectInfo&           m_project;
        std::atomic<bool>            m_exit_requested{false};
    };

} // namespace wmoge::app
