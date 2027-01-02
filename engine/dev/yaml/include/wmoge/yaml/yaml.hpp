// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace wmoge::yaml {

    enum class Kind : u8 {
        Scalar,
        List,
        Map,
    };

    /** @brief Parsed YAML or JSON value with its position. Members keep the order of the file. */
    struct Node {
        Kind              kind = Kind::Scalar;
        std::string       key;            ///< Empty except for members of a map.
        std::string       value;          ///< Text of a scalar.
        bool              quoted = false; ///< The scalar is written as text and never a number, boolean or null.
        u32               line   = 0;
        std::vector<Node> children;

        [[nodiscard]] const Node* find(std::string_view name) const {
            for (const Node& child : children) {
                if (child.key == name) {
                    return &child;
                }
            }

            return nullptr;
        }
    };

    /** @brief First problem of a document. The message is empty on success. */
    struct Error {
        std::string message;
        u32         line = 0;
    };

    /** @brief Parse one document whose root is a map. */
    [[nodiscard]] Error parse(const std::string& file, const std::string& text, Node& out_root);

} // namespace wmoge::yaml
