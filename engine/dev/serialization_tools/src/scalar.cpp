// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scalar_internal.hpp"

#include <wmoge/serialization_tools/node_id.hpp>

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <system_error>

namespace wmoge::serialization_tools {

    using schema_tools::ValueDescription;
    using schema_tools::ValueKind;

    namespace {

        template<typename T>
        [[nodiscard]] bool parse_whole(StringView text, T& out_value) {
            const char* const end    = text.data() + text.size();
            const auto        result = std::from_chars(text.data(), end, out_value);
            return result.ec == std::errc{} && result.ptr == end;
        }

        [[nodiscard]] int get_hex_digit(char c) noexcept {
            return c >= '0' && c <= '9'   ? c - '0'
                   : c >= 'a' && c <= 'f' ? c - 'a' + 10
                   : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                          : -1;
        }

    } // namespace

    bool parse_integer(StringView text, const ValueDescription& type, u64& out_value) {
        const u32 unused = static_cast<u32>(64 - type.size * 8);
        if (type.kind == ValueKind::Signed) {
            i64 value = 0;
            if (!parse_whole(text, value) || static_cast<i64>(static_cast<u64>(value) << unused) >> unused != value) {
                return false;
            }

            out_value = static_cast<u64>(value);
            return true;
        }

        u64 value = 0;
        if (!parse_whole(text, value) || value << unused >> unused != value) {
            return false;
        }

        out_value = value;
        return true;
    }

    bool parse_float(StringView text, const ValueDescription& type, f64& out_value) {
        // The check excludes hexadecimal numbers, infinity and leading spaces, which strtod accepts.
        if (text.empty() || text.find_first_not_of("0123456789.eE+-") != StringView::npos) {
            return false;
        }

        const std::string copy(text);
        char*             end = nullptr;
        const f64         value =
            type.size == sizeof(f32) ? f64{std::strtof(copy.c_str(), &end)} : std::strtod(copy.c_str(), &end);
        if (end != copy.c_str() + copy.size() || !std::isfinite(value)) {
            return false;
        }

        out_value = value;
        return true;
    }

    bool parse_uuid(StringView text, Uuid& out_id) {
        if (text.size() != 36) {
            return false;
        }

        Uuid  id;
        usize digits = 0;
        for (usize i = 0; i < text.size(); ++i) {
            if (i == 8 || i == 13 || i == 18 || i == 23) {
                if (text[i] != '-') {
                    return false;
                }

                continue;
            }

            const int digit = get_hex_digit(text[i]);
            if (digit < 0) {
                return false;
            }

            u8& value = id.bytes[digits++ / 2];
            value     = static_cast<u8>(value << 4 | digit);
        }

        out_id = id;
        return true;
    }

    bool parse_node_id(StringView text, Uuid& out_id) {
        u64        number = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || !number) {
            return false;
        }

        out_id = make_node_id(number);
        return true;
    }

    std::string format_integer(u64 value, const ValueDescription& type) {
        return type.kind == ValueKind::Signed ? std::to_string(static_cast<i64>(value)) : std::to_string(value);
    }

    std::string format_float(f64 value, const ValueDescription& type) {
        char       text[64];
        const auto result = type.size == sizeof(f32) ? std::to_chars(text, text + sizeof(text), static_cast<f32>(value))
                                                     : std::to_chars(text, text + sizeof(text), value);
        return {text, result.ptr};
    }

    std::string format_uuid(const Uuid& id) {
        constexpr char DIGITS[] = "0123456789abcdef";
        std::string    text;
        for (usize i = 0; i < sizeof(id.bytes); ++i) {
            if (i == 4 || i == 6 || i == 8 || i == 10) {
                text += '-';
            }

            text += DIGITS[id.bytes[i] >> 4];
            text += DIGITS[id.bytes[i] & 15];
        }

        return text;
    }

    bool is_utf8(StringView text) noexcept {
        for (usize i = 0; i < text.size();) {
            const u8 first = static_cast<u8>(text[i++]);
            if (first < 0x80) {
                continue;
            }

            const u32 count = first >> 5 == 0x6 ? 1 : first >> 4 == 0xe ? 2 : first >> 3 == 0x1e ? 3 : 0;
            if (!count || count > text.size() - i) {
                return false;
            }

            u32 code = first & (0x3fu >> count);
            for (u32 j = 0; j < count; ++j) {
                const u8 next = static_cast<u8>(text[i++]);
                if (next >> 6 != 2) {
                    return false;
                }

                code = code << 6 | (next & 0x3fu);
            }

            constexpr u32 SMALLEST[] = {0, 0x80, 0x800, 0x10000};
            if (code < SMALLEST[count] || code > 0x10ffff || (code >= 0xd800 && code < 0xe000)) {
                return false;
            }
        }

        return true;
    }

} // namespace wmoge::serialization_tools
