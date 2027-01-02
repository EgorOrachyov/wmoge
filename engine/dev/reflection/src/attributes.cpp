// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/reflection/attributes.hpp>

#include <algorithm>

namespace wmoge::reflection {

    namespace {

        /** @brief Return the text up to the first delimiter outside of quotes and remove both from the input. */
        [[nodiscard]] StringView take_until(StringView& text, StringView delimiters) {
            bool  quoted = false;
            usize end    = 0;
            for (; end < text.size(); ++end) {
                if (quoted && text[end] == '\\') {
                    ++end;
                } else if (text[end] == '"') {
                    quoted = !quoted;
                } else if (!quoted && delimiters.find(text[end]) != StringView::npos) {
                    break;
                }
            }

            const StringView result = text.substr(0, end);
            text.remove_prefix(end);
            return result;
        }

        void skip(StringView& text, StringView characters) {
            text.remove_prefix(std::min(text.find_first_not_of(characters), text.size()));
        }

    } // namespace

    std::vector<Attribute> parse_attributes(StringView attributes) {
        std::vector<Attribute> result;
        while (!attributes.empty()) {
            Attribute& attribute = result.emplace_back();
            attribute.name       = take_until(attributes, "(,");
            if (attributes.starts_with('(')) {
                while (!attributes.empty() && !attributes.starts_with(')')) {
                    skip(attributes, "(, ");
                    attribute.args.push_back(take_until(attributes, ",)"));
                }

                skip(attributes, ")");
            }

            skip(attributes, ", ");
        }

        return result;
    }

    std::string unquote(StringView argument) {
        std::string result;
        for (usize i = 1; i + 1 < argument.size(); ++i) {
            char c = argument[i];
            if (c == '\\') {
                c = argument[++i];
                c = c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
            }

            result += c;
        }

        return result;
    }

} // namespace wmoge::reflection
