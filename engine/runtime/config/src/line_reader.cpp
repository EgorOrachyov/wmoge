// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/line_reader.hpp>

#include <algorithm>

namespace wmoge::config {

    namespace {

        constexpr StringView BYTE_ORDER_MARK = "\xef\xbb\xbf";

    } // namespace

    StringView trim(StringView text) noexcept {
        constexpr StringView SPACES = " \t";
        const usize          first  = std::min(text.find_first_not_of(SPACES), text.size());
        text.remove_prefix(first);
        return text.substr(0, text.find_last_not_of(SPACES) + 1);
    }

    Line parse_line(StringView text) noexcept {
        const usize separator = text.find('=');
        if (separator == StringView::npos) {
            return {.name = trim(text), .value = {}};
        }

        return {.name = trim(text.substr(0, separator)), .value = trim(text.substr(separator + 1)), .has_value = true};
    }

    LineReader::LineReader(StringView text) noexcept
        : m_text(text) {
        if (m_text.starts_with(BYTE_ORDER_MARK)) {
            m_text.remove_prefix(BYTE_ORDER_MARK.size());
        }
    }

    bool LineReader::read(Line& out_line) noexcept {
        while (!m_text.empty()) {
            ++m_number;
            const usize end  = std::min(m_text.find('\n'), m_text.size());
            StringView  line = m_text.substr(0, end);
            m_text.remove_prefix(std::min(end + 1, m_text.size()));
            if (line.ends_with('\r')) {
                line.remove_suffix(1);
            }

            line = trim(line);
            if (!line.empty() && !line.starts_with('#')) {
                out_line        = parse_line(line);
                out_line.number = m_number;
                return true;
            }
        }

        return false;
    }

} // namespace wmoge::config
