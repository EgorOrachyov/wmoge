// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::config {

    /** @brief One `name = value`. Views refer to the text that was read. */
    struct Line {
        StringView name;              ///< The whole line if it has no value.
        StringView value;             ///< May be empty.
        u32        number    = 0;     ///< Starts at one.
        bool       has_value = false; ///< The line contains `=`.
    };

    /** @brief Split one line without a line break. */
    [[nodiscard]] WG_ENGINE_API Line parse_line(StringView text) noexcept;

    /** @brief Return a text without spaces and tabs around it. */
    [[nodiscard]] WG_ENGINE_API StringView trim(StringView text) noexcept;

    /** @brief Reads the lines of a file in the format of settings. Skips empty lines and comments. */
    class LineReader {
    public:
        WG_ENGINE_API explicit LineReader(StringView text) noexcept;

        /** @brief Read the next line. Return false at the end. */
        [[nodiscard]] WG_ENGINE_API bool read(Line& out_line) noexcept;

    private:
        StringView m_text;
        u32        m_number = 0;
    };

} // namespace wmoge::config
