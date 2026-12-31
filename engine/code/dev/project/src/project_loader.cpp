// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/project/project_loader.hpp>

#include "log_internal.hpp"

#include <wmoge/core/environment.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/project/plugin_file.hpp>
#include <wmoge/project/project_file.hpp>

#include <algorithm>
#include <iterator>

namespace wmoge::project {

    namespace {

#if WG_PLATFORM_WINDOWS
        constexpr Platform   PLATFORM       = Platform::Windows;
        constexpr StringView LIBRARY_SUFFIX = ".dll";
#elif WG_PLATFORM_MACOS
        constexpr Platform   PLATFORM       = Platform::Macos;
        constexpr StringView LIBRARY_SUFFIX = ".dylib";
#else
        constexpr Platform   PLATFORM       = Platform::Linux;
        constexpr StringView LIBRARY_SUFFIX = ".so";
#endif

        /** @brief Return the sorted paths of all files with an extension in one folder, which may be absent. */
        [[nodiscard]] std::vector<std::string>
        find_files(io::FileSystem& files, const std::string& folder, StringView extension) {
            std::vector<std::string> paths;
            // The file system reports failures other than absence.
            static_cast<void>(files.enumerate(folder, [&](const io::FolderEntry& entry) {
                if (entry.info.type == io::FileType::File && io::get_extension(entry.name) == extension) {
                    paths.push_back(folder + (folder.ends_with('/') ? "" : "/") + std::string(entry.name));
                }
            }));
            std::ranges::sort(paths);
            return paths;
        }

        [[nodiscard]] Result<std::string> read_text(io::FileSystem& files, const std::string& path) {
            const Result<io::FileHandle> file = files.open(path);
            WG_TRY(file.status());
            std::string  text(static_cast<usize>(files.get_size(file.value())), '\0');
            const Status status = files.read(file.value(), 0, std::as_writable_bytes(Span<char>(text)));
            files.close(file.value());
            WG_TRY(status);
            return text;
        }

        void report(const serialization_tools::Diagnostics& diagnostics) {
            for (const auto& item : diagnostics.items) {
                WG_LOG_ERROR(
                    LOG_PROJECT,
                    "{}:{}: {}{}{}",
                    diagnostics.file,
                    item.line,
                    item.path,
                    item.path.empty() ? "" : ": ",
                    item.message
                );
            }
        }

    } // namespace

    Result<app::ProjectInfo> YamlProjectLoader::load(io::FileSystem& files) {
        const std::vector<std::string> paths = find_files(files, "project:/", "wgame");
        if (paths.size() != 1) {
            WG_LOG_ERROR(LOG_PROJECT, "Expected one '.wgame' file in the project folder, found {}", paths.size());
            return paths.empty() ? StatusCode::NotFound : StatusCode::InvalidArgument;
        }

        const Result<std::string> text = read_text(files, paths[0]);
        WG_TRY(text.status());
        app::ProjectDescSource           project;
        serialization_tools::Diagnostics diagnostics;
        if (!parse_project_file(paths[0], text.value(), project, diagnostics)) {
            report(diagnostics);
            return StatusCode::InvalidArgument;
        }

        m_name     = std::move(project.name);
        m_selected = std::move(project.plugins);
        m_selected_views.assign(m_selected.begin(), m_selected.end());
        m_plugins.clear();
        for (const PluginDomain domain : {PluginDomain::Runtime, PluginDomain::Dev, PluginDomain::Editor}) {
            find_plugins(files, std::string(to_string(domain)));
        }

        // Views into the strings are safe only after the last plugin was added.
        m_available.clear();
        std::ranges::copy_if(m_table, std::back_inserter(m_available), [](const auto& entry) { return entry.entry; });
        for (Plugin& plugin : m_plugins) {
            plugin.dependency_views.assign(plugin.dependencies.begin(), plugin.dependencies.end());
            m_available.push_back({.name = plugin.name, .path = plugin.path, .dependencies = plugin.dependency_views});
        }

        return app::ProjectInfo{.name = m_name, .plugins = m_selected_views, .available = m_available};
    }

    void YamlProjectLoader::find_plugins(io::FileSystem& files, const std::string& domain) {
        for (const std::string& path : find_files(files, "engine:/plugins/" + domain, "wgplugin")) {
            const Result<std::string> text = read_text(files, path);
            if (!text) {
                continue;
            }

            PluginFileSource                 file;
            serialization_tools::Diagnostics diagnostics;
            if (!parse_plugin_file(path, text.value(), file, diagnostics)) {
                report(diagnostics);
                continue;
            }

            const bool is_linked =
                std::ranges::any_of(m_table, [&](const auto& entry) { return entry.entry && entry.name == file.name; });
            const bool is_supported =
                file.platforms.empty() || std::ranges::find(file.platforms, PLATFORM) != file.platforms.end();
            if (!is_supported) {
                WG_LOG_INFO(LOG_PROJECT, "Plugin '{}' does not support this platform", file.name);
            }

            if (is_supported && !is_linked) {
                std::string library = "plugins/" + domain + "/wmoge_plugin_" + file.name;
                library += LIBRARY_SUFFIX;
                m_plugins.push_back({
                    .name             = std::move(file.name),
                    .path             = std::move(library),
                    .dependencies     = std::move(file.dependencies),
                    .dependency_views = {},
                });
            }
        }
    }

} // namespace wmoge::project
