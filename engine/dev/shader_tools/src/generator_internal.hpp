// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "declaration_internal.hpp"

#include <string>

namespace wmoge::shader_tools {

    /** @brief Suffixes after the name of the shader. */
    inline constexpr std::string_view HLSL_SUFFIX = ".generated.hlsl";
    inline constexpr std::string_view CPP_SUFFIX  = ".generated.hpp";

    /** @brief Global tables of set 0, declared by bindless.hlsl. */
    inline constexpr std::string_view BINDLESS_NAMES[] = {"g_textures", "g_samplers"};

    /** @brief Name of the root constants in HLSL. */
    inline constexpr std::string_view CONSTANTS_NAME = "constants";

    [[nodiscard]] std::string generate_hlsl(const ShaderDecl& shader);

    /** @brief The set name is part of the include paths. */
    [[nodiscard]] std::string generate_cpp(const std::string& set_name, const ShaderDecl& shader);

    /** @brief Path of the generated HLSL file below the `generated` directory. */
    [[nodiscard]] std::filesystem::path get_hlsl_path(const ShaderDecl& shader);

    [[nodiscard]] std::filesystem::path get_cpp_path(const std::string& set_name, const ShaderDecl& shader);

} // namespace wmoge::shader_tools
