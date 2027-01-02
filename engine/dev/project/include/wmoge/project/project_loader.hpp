// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/app/project.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/plugin/plugin_manager.hpp>

#include <string>
#include <vector>

namespace wmoge::project {

    /**
     * @brief Reads the single `.wgame` file of the project folder.
     *
     * Plugins that are linked into the executable come from its table. All others come from the `.wgplugin` files below
     * `engine:/plugins/`. Invalid files and plugins for other platforms are skipped, so only selecting them fails.
     */
    class YamlProjectLoader final : public app::ProjectLoader {
    public:
        /** @brief Pass `plugin::get_plugin_table()` in static builds. Entries without an entry point are ignored. */
        explicit YamlProjectLoader(Span<const plugin::AvailablePlugin> table = {}) noexcept
            : m_table(table) {}

        [[nodiscard]] Result<app::ProjectInfo> load(io::FileSystem& files) override;

    private:
        struct Plugin {
            std::string              name;
            std::string              path;
            std::vector<std::string> dependencies;
            std::vector<StringView>  dependency_views;
        };

        void find_plugins(io::FileSystem& files, const std::string& domain);

    private:
        Span<const plugin::AvailablePlugin>  m_table;
        std::string                          m_name;
        std::vector<std::string>             m_selected;
        std::vector<StringView>              m_selected_views;
        std::vector<std::string>             m_renderers;
        std::vector<StringView>              m_renderer_views;
        std::vector<Plugin>                  m_plugins;
        std::vector<plugin::AvailablePlugin> m_available;
    };

} // namespace wmoge::project
