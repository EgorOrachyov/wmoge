// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::config {

    /** @brief Convert text to a value and check it. On failure the value stays unchanged. */
    [[nodiscard]] bool parse_value(const schema::Setting& setting, StringView text, void* out_value) noexcept;

    /** @brief Check limits, and that the text form reads back as the same value. */
    [[nodiscard]] bool is_valid_value(const schema::Setting& setting, const void* value) noexcept;

    [[nodiscard]] bool is_equal_value(const schema::Setting& setting, const void* a, const void* b) noexcept;

    void copy_value(const schema::Setting& setting, const void* source, void* out_value) noexcept;

    /** @brief Return the largest size of the text form. */
    [[nodiscard]] usize get_max_text_size(const schema::Setting& setting) noexcept;

    /** @brief Write a valid value to a buffer of sufficient size and return its text. */
    [[nodiscard]] StringView
    format_value(const schema::Setting& setting, const void* value, Span<char> buffer) noexcept;

} // namespace wmoge::config
