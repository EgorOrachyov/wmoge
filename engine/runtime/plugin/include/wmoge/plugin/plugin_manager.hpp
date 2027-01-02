// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/plugin/plugin_desc.hpp>

namespace wmoge::plugin {

    /** @brief A plugin that can be selected. It has either an entry point or a library. */
    struct AvailablePlugin {
        StringView             name;
        PluginEntry            entry = nullptr; ///< Set for plugins that are linked into the executable.
        StringView             path;            ///< Absolute path of the library in UTF-8.
        Span<const StringView> dependencies;
    };

    /** @brief All views are borrowed for the duration of the call. */
    struct PluginLoadDesc {
        Span<const AvailablePlugin> available;
        Span<const StringView>      selected; ///< Without dependencies, which are added automatically.
    };

    /**
     * @brief Resolves, loads and checks the selected plugins and runs their registration.
     *
     * Failures are logged. Libraries stay loaded until the process exits, including those that failed a check. The
     * manager can be destroyed after registration.
     *
     * @par Thread safety
     * Use only the main thread.
     */
    class PluginManager {
    public:
        explicit PluginManager(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_plugins(allocator) {}

        PluginManager(const PluginManager&)            = delete;
        PluginManager& operator=(const PluginManager&) = delete;

        /**
         * @brief Load the selected plugins and their dependencies once. Dependencies come first and are checked before
         * their dependents load.
         * @return NotFound for unknown plugins and missing libraries, InvalidArgument for duplicates, cycles, missing
         * entry points and wrong names, VersionMismatch for another build.
         */
        [[nodiscard]] WG_ENGINE_API Status load(const PluginLoadDesc& desc) noexcept;

        /** @brief Let every plugin add its schema types in dependency order. Stop at the first failure. */
        [[nodiscard]] WG_ENGINE_API Status register_types(PluginContext& context) const noexcept;

        /** @brief Let every plugin add its services in dependency order. Stop at the first failure. */
        [[nodiscard]] WG_ENGINE_API Status register_services(PluginContext& context) const noexcept;

        /** @brief Return the loaded plugins with dependencies before their dependents. */
        [[nodiscard]] Span<const PluginDesc* const> plugins() const noexcept { return m_plugins.as_span(); }

    private:
        Allocator&               m_allocator;
        Array<const PluginDesc*> m_plugins;
        bool                     m_loaded = false;
    };

    /**
     * @brief Plugins that CMake selected for this executable with `wmoge_select_plugins`, which generates the function.
     * Static builds provide entry points. Shared builds provide library paths relative to the folder of the executable.
     */
    [[nodiscard]] Span<const AvailablePlugin> get_plugin_table() noexcept;

} // namespace wmoge::plugin
