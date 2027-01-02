// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace wmoge::schema_tools::detail {

    namespace fs = std::filesystem;

    using Text       = std::string;
    using Attributes = std::map<Text, std::vector<Text>>; ///< Arguments by attribute name.

    /** @brief Largest cooked type in bytes, bounded by the block size limit. */
    constexpr u32 MAX_TYPE_SIZE = 0x7fffffff;

    /** @brief Field type as written, completed by the resolver. */
    struct Shape {
        Text               name;
        std::vector<Shape> args;                    ///< Element type of a container or target of a reference.
        u32                count = 0;               ///< Array length or string capacity. Zero if not fixed.
        Text               cooked;                  ///< C++ type in cooked data.
        Text               source;                  ///< C++ type in editable data.
        Text               kind = "Value";          ///< Enumerator of schema::Kind.
        Text               signature;               ///< Contribution to the layout hash.
        Text               target;                  ///< Full name of the referenced, nested or enum type.
        u32                size                = 0; ///< Inline bytes in cooked data.
        u32                alignment           = 0;
        bool               dynamic             = false; ///< Contains data of variable size.
        bool               contains_asset_refs = false;
        bool               contains_entities   = false;
    };

    /** @brief Field, or named value of an enum. */
    struct Member {
        Text       name;
        Text       location; ///< File, line and column for diagnostics.
        Text       docs;
        Text       value; ///< Default or enum value as written, a list as `[1,2,3]`. Empty if none.
        Attributes attributes;
        Shape      shape;
        u32        offset = 0; ///< Position in the cooked struct.
    };

    /** @brief Declared type. The resolver computes its layout. */
    struct Decl {
        Text                 kind; ///< Schema keyword.
        Text                 name;
        Text                 space;    ///< Schema namespace.
        Text                 location; ///< File, line and column for diagnostics.
        Text                 docs;
        Text                 base; ///< Underlying type of an enum.
        Text                 file;
        Attributes           attributes;
        std::vector<Member>  members; ///< Members in schema order.
        std::vector<Member*> order;   ///< Cooked fields in layout order.
        u32                  size                = 0;
        u32                  alignment           = 1;
        u64                  hash                = 0;     ///< Layout hash. Zero until resolved.
        bool                 split               = false; ///< Needs a separate editable struct.
        bool                 dynamic             = false; ///< Not allowed in components.
        bool                 busy                = false; ///< Being resolved, which detects recursion.
        bool                 contains_asset_refs = false;
        bool                 contains_entities   = false;

        bool is_enumeration() const { return kind == "enum" || kind == "flags"; }
        Text get_full_name() const { return space + "." + name; }
        Text get_cooked_name() const { return kind == "asset" ? name + "Desc" : name; }
        Text get_source_name() const { return split || kind == "asset" ? name + "Source" : name; }
    };

    /** @brief Read an entire file. Return empty text if it cannot be opened. */
    inline Text read_file(const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), {}};
    }

    /** @brief Check for a name that is also valid in generated C++. */
    inline bool is_identifier(const Text& s) {
        static const Text reserved =
            " alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t char32_t "
            "class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield "
            "decltype default delete do double dynamic_cast else enum explicit export extern false float for friend "
            "goto if inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq private "
            "protected public register reinterpret_cast requires return short signed sizeof static static_assert "
            "static_cast struct switch template this thread_local throw true try typedef typeid typename union "
            "unsigned using virtual void volatile wchar_t while xor xor_eq ";
        return !s.empty() && std::isalpha(static_cast<unsigned char>(s.front()))
               && s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") == Text::npos
               && s.find("__") == Text::npos && reserved.find(" " + s + " ") == Text::npos;
    }

    /** @brief Check for a string token, including its quotes. */
    inline bool is_quoted(const Text& s) {
        return s.size() >= 2 && s.front() == '"' && s.back() == '"';
    }

    /** @brief Import statement of a schema file. */
    struct Import {
        Text path;     ///< Relative to the importing file, or below the schemas of another module.
        Text location; ///< File, line and column for diagnostics.
        Text module{}; ///< Module in angle brackets. Empty for a file of the same module.
    };

    /** @brief Recursive descent parser of one schema file. Stops at the first error. */
    struct Parser {
        Text                file;
        Text                input;
        Text                token;    ///< Current token. Empty at the end of the file.
        Text                location; ///< Position of the current token.
        Text                error;    ///< First error with its location. Empty on success.
        Text                docs;     ///< Documentation collected for the next item.
        usize               pos    = 0;
        usize               line   = 1;
        usize               column = 1;
        std::vector<Import> imports;
        std::vector<Decl>   declarations;

        /** @brief Return the next character, or zero at the end of the file. */
        char peek() const { return input[pos]; }

        /** @brief Consume one character and track its position. */
        void advance() {
            if (input[pos++] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }

        /** @brief Record an error at the current token unless one exists. */
        void fail(const Text& message) {
            if (error.empty()) {
                error = location + ": " + message + " near '" + token + "'";
            }
        }

        /** @brief Read the next token and collect documentation before it. */
        void next() {
            if (!error.empty()) {
                return;
            }

            while (true) {
                while (std::isspace(static_cast<unsigned char>(peek()))) {
                    advance();
                }

                if (input.compare(pos, 2, "//") != 0) {
                    break;
                }

                const bool doc   = input.compare(pos, 3, "///") == 0;
                const auto begin = pos;
                while (peek() && peek() != '\n' && peek() != '\r') {
                    advance();
                }

                if (doc) {
                    docs += input.substr(begin + 3, pos - begin - 3) + "\n";
                }
            }

            location         = file + ":" + std::to_string(line) + ":" + std::to_string(column);
            const auto start = pos;
            const char c     = peek();
            if (!c) {
                token.clear();
                if (pos < input.size()) {
                    fail("unexpected NUL");
                }

                return;
            }

            advance();
            if (c == '"') {
                while (peek() && peek() != '"') {
                    if (static_cast<unsigned char>(peek()) < 32) {
                        fail("invalid string");
                        return;
                    }

                    if (peek() == '\\') {
                        advance();
                        if (!peek() || Text("nrt\\\"").find(peek()) == Text::npos) {
                            fail("invalid escape");
                            return;
                        }
                    }

                    advance();
                }

                if (!peek()) {
                    fail("expected closing quote");
                    return;
                }

                advance();
            } else if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
                const bool numeric = c == '-' || std::isdigit(static_cast<unsigned char>(c));
                while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_'
                       || (numeric && (peek() == '.' || peek() == '-' || peek() == '+'))) {
                    advance();
                }
            }

            token = input.substr(start, pos - start);
        }

        /** @brief Return the current token and read the next one. */
        Text take() {
            auto s = token;
            next();
            return s;
        }

        /** @brief Consume the current token if it matches. */
        bool accept(const Text& s) {
            if (!error.empty() || token != s) {
                return false;
            }

            next();
            return true;
        }

        /** @brief Consume a required token. */
        void expect(const Text& s) {
            if (!accept(s)) {
                fail("expected " + s);
            }
        }

        /** @brief Read an identifier. */
        Text name() {
            if (!is_identifier(token)) {
                fail("expected identifier");
            }

            return take();
        }

        /** @brief Read identifiers separated by dots. */
        Text qualified() {
            auto s = name();
            while (accept(".")) {
                s += "." + name();
            }

            return s;
        }

        /** @brief Read a default or enum value. The elements of a list are joined without spaces. */
        Text value() {
            if (!accept("[")) {
                return take();
            }

            Text list = "[";
            do {
                list += (list.size() > 1 ? "," : "") + take();
            } while (accept(","));
            expect("]");
            return list + "]";
        }

        /** @brief Read an optional attribute list in brackets. */
        Attributes attrs() {
            Attributes result;
            if (accept("[")) {
                do {
                    if (result.contains(token)) {
                        fail("duplicate attribute");
                    }

                    auto& args = result[name()];
                    if (accept("(")) {
                        do {
                            args.push_back(take());
                        } while (accept(","));
                        expect(")");
                    }
                } while (accept(","));
                expect("]");
            }

            return result;
        }

        /** @brief Read a field type. */
        Shape shape(u32 depth = 0) {
            Shape s;
            if (depth > 32) {
                fail("too many nested types");
                return s;
            }

            s.name = token == "bool" ? take() : qualified();
            if (s.name == "string" && accept("<")) {
                const auto end    = token.data() + token.size();
                const auto result = std::from_chars(token.data(), end, s.count);
                if (result.ec != std::errc{} || result.ptr != end || !s.count || s.count > MAX_TYPE_SIZE - 15) {
                    fail("expected positive string capacity");
                }

                next();
                expect(">");
            } else if (s.name == "array" || s.name == "optional" || s.name == "ref") {
                expect("<");
                s.args.push_back(shape(depth + 1));
                if (s.name == "array" && accept(",")) {
                    auto end    = token.data() + token.size();
                    auto result = std::from_chars(token.data(), end, s.count);
                    if (result.ec != std::errc{} || result.ptr != end || !s.count) {
                        fail("expected positive array length");
                    }

                    next();
                }

                expect(">");
            }

            return s;
        }

        /** @brief Read `module/path>` after an opening bracket, which is the current token. */
        bool parse_module_import() {
            const usize begin = pos;
            while (peek() && peek() != '>' && peek() != '\n') {
                advance();
            }

            const Text  text      = input.substr(begin, pos - begin);
            const usize separator = text.find('/');
            if (peek() != '>' || separator == Text::npos || !is_identifier(text.substr(0, separator))
                || separator + 1 == text.size()) {
                fail("expected <module/path.wgschema>");
                return false;
            }

            advance();
            imports.push_back({text.substr(separator + 1), location, text.substr(0, separator)});
            return true;
        }

        /** @brief Parse the entire file into imports and declarations. */
        void parse() {
            next();
            expect("namespace");
            const auto space = qualified();
            docs.clear();
            expect(";");
            while (accept("import")) {
                if (token == "<") {
                    if (!parse_module_import()) {
                        return;
                    }
                } else if (is_quoted(token)) {
                    imports.push_back({token.substr(1, token.size() - 2), location});
                } else {
                    fail("expected import path");
                    return;
                }

                next();
                docs.clear();
                expect(";");
            }

            while (error.empty() && !token.empty()) {
                Decl d;
                d.file     = file;
                d.space    = space;
                d.location = location;
                d.docs     = std::exchange(docs, {});
                d.kind     = token;
                if (!d.is_enumeration() && d.kind != "asset" && d.kind != "component" && d.kind != "struct") {
                    fail("expected declaration");
                    return;
                }

                next();
                d.name = name();
                if (d.is_enumeration()) {
                    expect(":");
                    d.base = take();
                }

                d.attributes = attrs();
                expect("{");
                std::set<Text> seen;
                while (error.empty() && token != "}") {
                    Member m;
                    m.location = location;
                    m.docs     = std::exchange(docs, {});
                    if (!seen.insert(token).second) {
                        fail("duplicate member");
                    }

                    m.name = name();
                    if (!d.is_enumeration()) {
                        expect(":");
                        m.shape = shape();
                    }

                    if (accept("=")) {
                        m.value = value();
                    }

                    if (!d.is_enumeration()) {
                        m.attributes = attrs();
                        expect(";");
                    }

                    d.members.push_back(std::move(m));
                    if (d.is_enumeration() && !accept(",")) {
                        break;
                    }
                }

                docs.clear();
                expect("}");
                declarations.push_back(std::move(d));
            }
        }
    };

} // namespace wmoge::schema_tools::detail
