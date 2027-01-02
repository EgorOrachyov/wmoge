// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/plugin/plugin_manager.hpp>

namespace wmoge::io {
    class FileSystem;
} // namespace wmoge::io

namespace wmoge::app {

    /** @brief Contents of a project. All views are borrowed while the program runs. */
    struct ProjectInfo {
        StringView             name;      ///< Also names the user folders.
        Span<const StringView> plugins;   ///< Selected plugins without their dependencies.
        Span<const StringView> renderers; ///< Names for `render::get_material_passes`. All if empty.

        /** @brief All plugins. Library paths may be relative to the folder of the executable. */
        Span<const plugin::AvailablePlugin> available;
    };

    /** @brief Reads the project description for programs that open different projects. */
    class ProjectLoader {
    public:
        virtual ~ProjectLoader() = default;

        /** @brief Read the project through the roots `project` and `engine`. The loader owns what the views refer to. */
        [[nodiscard]] virtual Result<ProjectInfo> load(io::FileSystem& files) = 0;
    };

    /**
     * @brief Reads the cooked project, which needs no YAML parser.
     * Plugins and their dependencies come from the table of the executable.
     */
    class CookedProjectLoader final : public ProjectLoader {
    public:
        static constexpr StringView PATH          = "project:/project.wgcooked";
        static constexpr usize      MAX_FILE_SIZE = 16 * 1024;
        static constexpr usize      MAX_PLUGINS   = 128;
        static constexpr usize      MAX_RENDERERS = 16;

        WG_ENGINE_API explicit CookedProjectLoader(Span<const plugin::AvailablePlugin> available) noexcept;
        WG_ENGINE_API ~CookedProjectLoader() override;

        [[nodiscard]] WG_ENGINE_API Result<ProjectInfo> load(io::FileSystem& files) override;

    private:
        static constexpr usize ALIGNMENT = 64;

        Span<const plugin::AvailablePlugin>   m_available;
        FixedArray<StringView, MAX_PLUGINS>   m_plugins;
        FixedArray<StringView, MAX_RENDERERS> m_renderers;
        byte m_memory[MAX_FILE_SIZE + ALIGNMENT]; ///< Holds the file at an aligned address.
    };

} // namespace wmoge::app
