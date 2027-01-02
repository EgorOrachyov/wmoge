// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <algorithm>
#include <string>

namespace wmoge::shader_tools {

    /** @brief Convert `SOFT_SHADOWS` to `soft_shadows`. */
    [[nodiscard]] inline std::string to_lower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        });
        return text;
    }

    /** @brief Convert `depth_only` to `DEPTH_ONLY`. */
    [[nodiscard]] inline std::string to_upper(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](char c) {
            return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        });
        return text;
    }

    /** @brief Convert `SOFT_SHADOWS` to `SoftShadows`. */
    [[nodiscard]] inline std::string to_pascal(const std::string& text) {
        std::string result;
        bool        is_start = true;
        for (const char c : to_lower(text)) {
            if (c != '_') {
                result += is_start && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
            }

            is_start = c == '_';
        }

        return result;
    }

} // namespace wmoge::shader_tools
