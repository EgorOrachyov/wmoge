// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <string>
#include <vector>

namespace wmoge::reflection {

    /** @brief Attribute of a type or field, borrowed from its description. */
    struct Attribute {
        StringView              name;
        std::vector<StringView> args; ///< Arguments as written in the schema, including quotes.
    };

    /** @brief Split the attributes of a description. */
    [[nodiscard]] std::vector<Attribute> parse_attributes(StringView attributes);

    /** @brief Return the text of a quoted argument without quotes and escapes. */
    [[nodiscard]] std::string unquote(StringView argument);

} // namespace wmoge::reflection
