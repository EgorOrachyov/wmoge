// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace wmoge::shader_tools {

    enum class YamlKind : u8 {
        Scalar,
        List,
        Map,
    };

    /** @brief Parsed YAML value with its position. Members keep the order of the file. */
    struct YamlNode {
        YamlKind              kind = YamlKind::Scalar;
        std::string           key;   ///< Empty except for members of a map.
        std::string           value; ///< Text of a scalar.
        u32                   line = 0;
        std::vector<YamlNode> children;

        [[nodiscard]] const YamlNode* find(std::string_view name) const {
            for (const YamlNode& child : children) {
                if (child.key == name) {
                    return &child;
                }
            }

            return nullptr;
        }
    };

    /** @brief Parse one document whose root is a map. Return an empty diagnostic on success. */
    [[nodiscard]] std::string parse_yaml(const std::string& file, const std::string& text, YamlNode& out_root);

} // namespace wmoge::shader_tools
