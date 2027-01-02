// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <string>
#include <vector>

namespace wmoge::serialization_tools {

    /** @brief One problem in a file or object. */
    struct Diagnostic {
        u32         line = 0; ///< Zero if the object does not come from a file.
        std::string path;     ///< Field such as `textures[2].texture`. Empty for problems of the whole file.
        std::string message;
    };

    /** @brief All problems found in one file or object. */
    struct Diagnostics {
        std::string             file; ///< Empty if the object does not come from a file.
        std::vector<Diagnostic> items;

        [[nodiscard]] bool empty() const noexcept { return items.empty(); }

        void add(u32 line, std::string path, std::string message);

        /** @brief Return one line of text per problem. */
        [[nodiscard]] std::string to_string() const;
    };

} // namespace wmoge::serialization_tools
