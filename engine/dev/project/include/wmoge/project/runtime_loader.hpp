// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/runtime/runtime_files.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>
#include <vector>

namespace wmoge::project {

    /**
     * @brief Reads the YAML files of the frame, worlds and system groups.
     *
     * A file of `project:/` replaces the one with the same path in `engine:/`. Plugins supply groups below
     * `engine:/plugins/<domain>/<plugin>/frame/groups/`, whose names start with the name of the plugin.
     */
    class YamlRuntimeLoader final : public runtime::RuntimeLoader {
    public:
        YamlRuntimeLoader() noexcept;
        ~YamlRuntimeLoader() override;

        [[nodiscard]] Result<runtime::RuntimeFiles>
        load(io::FileSystem& files, Allocator& allocator, const runtime::RuntimeFileNames& names) override;
        void release() override;

    private:
        struct State;

        std::unique_ptr<State> m_state;
    };

    /**
     * @brief Convert all frames and kinds of worlds that a project can use to the file of CookedRuntimeLoader.
     * Return false after adding the problems of each file.
     */
    [[nodiscard]] bool cook_runtime_files(
        io::FileSystem&                                files,
        std::vector<byte>&                             out_file,
        std::vector<serialization_tools::Diagnostics>& out_problems
    );

} // namespace wmoge::project
