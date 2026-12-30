// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <utility>
#include <wmoge/core/types.hpp>
#include <wmoge/schema_tools/compiler.hpp>

namespace wmoge::schema_tools::detail {
    using Text       = std::string;
    namespace fs     = std::filesystem;
    using Attributes = std::map<Text, std::vector<Text>>;

    struct Shape {
        Text               name;
        std::vector<Shape> args;
        unsigned           count{};
        Text               cooked, source, kind = "Value", signature, target;
        unsigned           size{}, alignment{};
        bool               dynamic{};
        bool               contains_asset_refs{};
    };

    struct Member {
        Text       name, location, docs, value;
        Attributes attributes;
        Shape      shape;
        unsigned   offset{};
    };

    struct Decl {
        Text                 kind, name, space, location, docs, base, file;
        Attributes           attributes;
        std::vector<Member>  members;
        std::vector<Member*> order;
        unsigned             size{}, alignment{1};
        unsigned long long   hash{};
        bool                 split{}, dynamic{}, busy{};
        bool                 contains_asset_refs{};
        bool enumeration() const { return kind == "enum" || kind == "flags"; }
        Text full() const { return space + "." + name; }
        Text cooked_name() const { return kind == "asset" ? name + "Desc" : name; }
        Text source_name() const { return split || kind == "asset" ? name + "Source" : name; }
    };

    inline Text read_file(const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), {}};
    }

    inline bool identifier(const Text& s) {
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

    inline bool is_quoted(const Text& s) {
        return s.size() >= 2 && s.front() == '"' && s.back() == '"';
    }

    struct Parser {
        Text  file, input, token, location, error, docs;
        usize pos{}, line{1}, column{1};
        struct Import {
            Text path, location;
        };
        std::vector<Import> imports;
        std::vector<Decl>   declarations;

        char peek() const { return input[pos]; }
        void advance() {
            if (input[pos++] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }
        void fail(const Text& message) {
            if (error.empty()) {
                error = location + ": " + message + " near '" + token + "'";
            }
        }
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
        Text take() {
            auto s = token;
            next();
            return s;
        }
        bool accept(const Text& s) {
            if (!error.empty() || token != s) {
                return false;
            }
            next();
            return true;
        }
        void expect(const Text& s) {
            if (!accept(s)) {
                fail("expected " + s);
            }
        }
        Text name() {
            if (!identifier(token)) {
                fail("expected identifier");
            }
            return take();
        }
        Text qualified() {
            auto s = name();
            while (accept(".")) {
                s += "." + name();
            }
            return s;
        }
        Attributes attrs() {
            Attributes result;
            if (accept("[")) {
                do {
                    auto key = name();
                    if (result.contains(key)) {
                        fail("duplicate attribute");
                    }
                    auto& args = result[key];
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
        Shape shape(unsigned depth = 0) {
            Shape s;
            if (depth > 32) {
                fail("too many nested types");
                return s;
            }
            s.name = token == "bool" ? take() : qualified();
            if (s.name == "string" && accept("<")) {
                const auto end    = token.data() + token.size();
                const auto result = std::from_chars(token.data(), end, s.count);
                if (result.ec != std::errc{} || result.ptr != end || !s.count || s.count > 0x7ffffff0u) {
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
        void parse() {
            next();
            expect("namespace");
            const auto space = qualified();
            expect(";");
            while (accept("import")) {
                if (!is_quoted(token)) {
                    fail("expected import path");
                    return;
                }
                imports.push_back({token.substr(1, token.size() - 2), location});
                next();
                expect(";");
            }
            while (error.empty() && !token.empty()) {
                Decl d;
                d.file     = file;
                d.space    = space;
                d.location = location;
                d.docs     = std::exchange(docs, {});
                d.kind     = take();
                if (!d.enumeration() && d.kind != "asset" && d.kind != "component" && d.kind != "struct") {
                    fail("expected declaration");
                    return;
                }
                d.name = name();
                if (d.enumeration()) {
                    expect(":");
                    d.base = take();
                }
                d.attributes = attrs();
                expect("{");
                std::set<Text> seen;
                while (error.empty() && !accept("}")) {
                    Member m;
                    m.location = location;
                    m.docs     = std::exchange(docs, {});
                    m.name     = name();
                    if (!seen.insert(m.name).second) {
                        fail("duplicate member " + m.name);
                    }
                    if (!d.enumeration()) {
                        expect(":");
                        m.shape = shape();
                    }
                    if (accept("=")) {
                        m.value = take();
                    }
                    if (!d.enumeration()) {
                        m.attributes = attrs();
                        expect(";");
                    }
                    d.members.push_back(std::move(m));
                    if (d.enumeration() && !accept(",")) {
                        expect("}");
                        break;
                    }
                }
                declarations.push_back(std::move(d));
            }
        }
    };
} // namespace wmoge::schema_tools::detail
