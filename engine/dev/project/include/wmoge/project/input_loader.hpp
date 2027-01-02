// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/input/input_files.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::project {

    /** @brief Reads `actions.yaml` and all `layouts/<name>.yaml` of a folder. */
    class YamlInputLoader final : public input::InputLoader {
    public:
        explicit YamlInputLoader(std::string folder = "project:/input");
        ~YamlInputLoader() override;

        [[nodiscard]] Result<input::InputFiles> load(io::FileSystem& files, Allocator& allocator) override;
        void release() override;

    private:
        struct State;

        std::string            m_folder;
        std::unique_ptr<State> m_state;
    };

    /**
     * @brief Convert the input files of a project to the file of CookedInputLoader. The output is empty for a project
     * without actions. Return false after adding the problems of each file.
     */
    [[nodiscard]] bool cook_input_files(
        io::FileSystem&                                files,
        std::vector<byte>&                             out_file,
        std::vector<serialization_tools::Diagnostics>& out_problems
    );

} // namespace wmoge::project
