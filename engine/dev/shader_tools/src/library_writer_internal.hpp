// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "declaration_internal.hpp"

#include <array>
#include <map>
#include <string>
#include <tuple>

namespace wmoge::shader_tools {

    struct CompiledStage {
        std::string        code;
        std::array<u32, 3> group_size{};
    };

    /** @brief Position of a stage: shader, pass index, option index and stage index. */
    using StageKey = std::tuple<std::string, usize, u32, usize>;

    using CompiledStages = std::map<StageKey, CompiledStage>;

    /** @brief Create the library file. Equal inputs yield equal bytes. Return an empty diagnostic on success. */
    [[nodiscard]] std::string
    write_library(const ShaderSet& shaders, const CompiledStages& stages, std::string& out_bytes);

} // namespace wmoge::shader_tools
