// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/unicode.hpp>

namespace wmoge::platform {

    namespace {

        constexpr char32_t INVALID = 0xFFFF'FFFFu;

        constexpr bool is_continuation(u8 unit) noexcept {
            return (unit & 0xC0) == 0x80;
        }

        /** @brief Advance past one character. Rejects overlong forms, surrogates and values above U+10FFFF. */
        char32_t decode_utf8(StringView text, usize& index) noexcept {
            const u8 lead = static_cast<u8>(text[index++]);
            if (lead < 0x80) {
                return lead;
            }

            usize    count   = 0;
            char32_t minimum = 0;
            char32_t code    = 0;
            if ((lead & 0xE0) == 0xC0) {
                count   = 1;
                minimum = 0x80;
                code    = lead & 0x1Fu;
            } else if ((lead & 0xF0) == 0xE0) {
                count   = 2;
                minimum = 0x800;
                code    = lead & 0x0Fu;
            } else if ((lead & 0xF8) == 0xF0) {
                count   = 3;
                minimum = 0x1'0000;
                code    = lead & 0x07u;
            } else {
                return INVALID;
            }

            if (count > text.size() - index) {
                return INVALID;
            }

            for (usize i = 0; i < count; ++i) {
                const u8 unit = static_cast<u8>(text[index++]);
                if (!is_continuation(unit)) {
                    return INVALID;
                }

                code = (code << 6) | (unit & 0x3Fu);
            }

            const bool is_surrogate = code >= 0xD800 && code <= 0xDFFF;
            return code < minimum || code > 0x10'FFFF || is_surrogate ? INVALID : code;
        }

        char32_t decode_utf16(std::u16string_view text, usize& index) noexcept {
            const char32_t lead = text[index++];
            if (lead < 0xD800 || lead > 0xDFFF) {
                return lead;
            }

            if (lead > 0xDBFF || index == text.size()) {
                return INVALID;
            }

            const char32_t trail = text[index++];
            if (trail < 0xDC00 || trail > 0xDFFF) {
                return INVALID;
            }

            return 0x1'0000 + ((lead - 0xD800) << 10) + (trail - 0xDC00);
        }

    } // namespace

    Result<std::u16string_view> convert_to_utf16(StringView text, Span<char16_t> buffer) noexcept {
        usize size = 0;
        for (usize i = 0; i < text.size();) {
            const char32_t code = decode_utf8(text, i);
            if (code == INVALID) {
                return StatusCode::InvalidArgument;
            }

            const usize count = code < 0x1'0000 ? 1 : 2;
            if (buffer.size() - size <= count) {
                return StatusCode::OutOfCapacity;
            }

            if (count == 1) {
                buffer[size++] = static_cast<char16_t>(code);
            } else {
                buffer[size++] = static_cast<char16_t>(0xD800 + ((code - 0x1'0000) >> 10));
                buffer[size++] = static_cast<char16_t>(0xDC00 + ((code - 0x1'0000) & 0x3FF));
            }
        }

        if (size == buffer.size()) {
            return StatusCode::OutOfCapacity;
        }

        buffer[size] = u'\0';
        return std::u16string_view{buffer.data(), size};
    }

    Result<StringView> convert_to_utf8(std::u16string_view text, Span<char> buffer) noexcept {
        usize size = 0;
        for (usize i = 0; i < text.size();) {
            const char32_t code = decode_utf16(text, i);
            if (code == INVALID) {
                return StatusCode::InvalidArgument;
            }

            const usize count = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x1'0000 ? 3 : 4;
            if (buffer.size() - size <= count) {
                return StatusCode::OutOfCapacity;
            }

            if (count == 1) {
                buffer[size++] = static_cast<char>(code);
                continue;
            }

            constexpr u8 LEAD_MARKS[] = {0, 0, 0xC0, 0xE0, 0xF0};
            usize        shift        = 6 * (count - 1);
            buffer[size++]            = static_cast<char>(LEAD_MARKS[count] | (code >> shift));
            while (shift != 0) {
                shift -= 6;
                buffer[size++] = static_cast<char>(0x80 | ((code >> shift) & 0x3F));
            }
        }

        if (size == buffer.size()) {
            return StatusCode::OutOfCapacity;
        }

        buffer[size] = '\0';
        return StringView{buffer.data(), size};
    }

    bool is_valid_utf8(StringView text) noexcept {
        for (usize i = 0; i < text.size();) {
            if (decode_utf8(text, i) == INVALID) {
                return false;
            }
        }

        return true;
    }

    StringView truncate_utf8(StringView text, usize max_size) noexcept {
        if (text.size() <= max_size) {
            return text;
        }

        usize size = max_size;
        while (size != 0 && is_continuation(static_cast<u8>(text[size]))) {
            --size;
        }

        return text.substr(0, size);
    }

} // namespace wmoge::platform
