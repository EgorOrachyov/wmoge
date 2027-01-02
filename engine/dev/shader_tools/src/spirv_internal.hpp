// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "declaration_internal.hpp"

#include <array>
#include <string>

namespace wmoge::shader_tools {

    /**
     * @brief Check that compiled code uses only declared resources and find its thread group size.
     * Return an empty diagnostic on success.
     */
    [[nodiscard]] std::string
    check_spirv(const ShaderDecl& shader, const std::string& code, std::array<u32, 3>& out_group_size);

    /** @brief Remove names, source and line numbers. */
    [[nodiscard]] std::string strip_spirv(const std::string& code);

} // namespace wmoge::shader_tools
