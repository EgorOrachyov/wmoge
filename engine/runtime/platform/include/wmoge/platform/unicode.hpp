// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <string_view>

namespace wmoge::platform {

    /**
     * @brief Convert into a caller buffer and add a terminator, which the view excludes.
     * Malformed input yields InvalidArgument and a small buffer OutOfCapacity.
     */
    [[nodiscard]] WG_ENGINE_API Result<std::u16string_view>
    convert_to_utf16(StringView text, Span<char16_t> buffer) noexcept;
    [[nodiscard]] WG_ENGINE_API Result<StringView>
    convert_to_utf8(std::u16string_view text, Span<char> buffer) noexcept;

    [[nodiscard]] WG_ENGINE_API bool is_valid_utf8(StringView text) noexcept;

    /** @brief Longest prefix of valid UTF-8 within the limit that keeps characters whole. */
    [[nodiscard]] WG_ENGINE_API StringView truncate_utf8(StringView text, usize max_size) noexcept;

} // namespace wmoge::platform
