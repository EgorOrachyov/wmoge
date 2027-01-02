// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/path.hpp>

#include <wmoge/platform/unicode.hpp>

#include <algorithm>

namespace wmoge::io {

    namespace {

        [[nodiscard]] constexpr char to_upper(char c) noexcept {
            return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        }

        [[nodiscard]] bool equals_ignoring_case(StringView text, StringView upper) noexcept {
            return std::ranges::equal(text, upper, {}, to_upper);
        }

        /** @brief Whether Windows maps the name to a device, with any extension. */
        [[nodiscard]] bool is_device_name(StringView segment) noexcept {
            StringView stem = segment.substr(0, segment.find('.'));
            while (stem.ends_with(' ')) {
                stem.remove_suffix(1);
            }

            for (const StringView name : {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"}) {
                if (equals_ignoring_case(stem, name)) {
                    return true;
                }
            }

            if (stem.size() < 4
                || !(
                    equals_ignoring_case(stem.substr(0, 3), "COM") || equals_ignoring_case(stem.substr(0, 3), "LPT")
                )) {
                return false;
            }

            // Windows also accepts the superscript digits one to three.
            const StringView number = stem.substr(3);
            return (number.size() == 1 && number[0] >= '0' && number[0] <= '9') || number == "\xC2\xB9"
                   || number == "\xC2\xB2" || number == "\xC2\xB3";
        }

        [[nodiscard]] bool is_valid_segment(StringView segment) noexcept {
            if (segment.empty() || segment == "." || segment == "..") {
                return false;
            }

            constexpr StringView RESERVED = "\\:<>\"|?*\x7F";
            for (const char c : segment) {
                if (static_cast<u8>(c) < 0x20 || RESERVED.find(c) != StringView::npos) {
                    return false;
                }
            }

            // Windows drops trailing periods and spaces.
            return !segment.ends_with('.') && !segment.ends_with(' ') && !is_device_name(segment);
        }

    } // namespace

    bool is_valid_root_name(StringView name) noexcept {
        const auto is_letter = [](char c) { return c >= 'a' && c <= 'z'; };
        return !name.empty() && name.size() <= MAX_ROOT_NAME_SIZE && is_letter(name.front())
               && std::ranges::all_of(name, [&](char c) { return is_letter(c) || (c >= '0' && c <= '9') || c == '_'; });
    }

    Result<PathParts> split_path(StringView path) noexcept {
        const usize colon = path.find(':');
        if (colon == StringView::npos || !path.substr(colon + 1).starts_with('/')
            || !is_valid_root_name(path.substr(0, colon)) || !platform::is_valid_utf8(path)) {
            return StatusCode::InvalidArgument;
        }

        const PathParts parts{.root = path.substr(0, colon), .location = path.substr(colon + 2)};
        StringView      rest = parts.location;
        while (!rest.empty()) {
            const usize slash = rest.find('/');
            if (!is_valid_segment(rest.substr(0, slash)) || slash == rest.size() - 1) {
                return StatusCode::InvalidArgument;
            }

            rest = slash == StringView::npos ? StringView{} : rest.substr(slash + 1);
        }

        return parts;
    }

    bool is_valid_path(StringView path) noexcept {
        return split_path(path).is_ok();
    }

    Result<StringView> join_path(StringView base, StringView location, Span<char> buffer) noexcept {
        const bool  needs_slash = !base.ends_with('/');
        const usize size        = base.size() + (needs_slash ? 1 : 0) + location.size();
        if (location.empty()) {
            return StatusCode::InvalidArgument;
        }

        if (size >= buffer.size()) {
            return StatusCode::OutOfCapacity;
        }

        auto end = std::ranges::copy(base, buffer.begin()).out;
        if (needs_slash) {
            *end++ = '/';
        }

        std::ranges::copy(location, end);
        buffer[size] = '\0';
        const StringView path{buffer.data(), size};
        if (!is_valid_path(path)) {
            return StatusCode::InvalidArgument;
        }

        return path;
    }

    StringView get_file_name(StringView path) noexcept {
        return path.substr(path.rfind('/') + 1);
    }

    StringView get_parent_path(StringView path) noexcept {
        const usize slash = path.rfind('/');
        if (slash == StringView::npos) {
            return path;
        }

        const bool is_below_root = slash > 0 && path[slash - 1] == ':';
        return path.substr(0, is_below_root ? slash + 1 : slash);
    }

    StringView get_extension(StringView path) noexcept {
        const StringView name = get_file_name(path);
        const usize      dot  = name.rfind('.');
        return dot == StringView::npos || dot == 0 ? StringView{} : name.substr(dot + 1);
    }

} // namespace wmoge::io
