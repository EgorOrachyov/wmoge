// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "parser_internal.hpp"

#include <wmoge/core/types.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <type_traits>

namespace wmoge::schema_tools::detail {

    /** @brief Hash text like StringId. Empty text gives zero. */
    inline u64 hash_text(const Text& text) {
        u64 h = 14695981039346656037ull;
        for (char c : text) {
            h = (h ^ static_cast<u8>(c)) * 1099511628211ull;
        }

        return text.empty() ? 0 : h;
    }

    /** @brief Convert a full schema name to a C++ name. */
    inline Text to_cpp_name(Text s) {
        for (usize i = 0; (i = s.find('.', i)) != Text::npos; i += 2) {
            s.replace(i, 1, "::");
        }

        return s;
    }

    /** @brief Round up to a multiple of a power of two. */
    inline u32 align_up(u32 n, u32 a) {
        return (n + a - 1) & ~(a - 1);
    }

    /** @brief Return the bytes of an integer type, or zero for other types. */
    inline u32 get_integer_size(const Text& s) {
        if (s.size() < 2 || (s[0] != 'u' && s[0] != 'i')) {
            return 0;
        }

        const auto bits = s.substr(1);
        return bits == "8" ? 1 : bits == "16" ? 2 : bits == "32" ? 4 : bits == "64" ? 8 : 0;
    }

    /** @brief Check for a decimal literal that fits an integer type. */
    inline bool is_integer(const Text& text, const Text& type) {
        const auto  bits  = get_integer_size(type) * 8;
        const usize first = text.starts_with('-') ? 1 : 0;
        if (!bits || (text.size() > first + 1 && text[first] == '0')) {
            return false;
        }

        const auto end = text.data() + text.size();
        if (type.front() == 'i') {
            i64  n{};
            auto result = std::from_chars(text.data(), end, n);
            return result.ec == std::errc{} && result.ptr == end
                   && (bits == 64 || (n >= -(i64{1} << (bits - 1)) && n < (i64{1} << (bits - 1))));
        }

        u64  n{};
        auto result = std::from_chars(text.data(), end, n);
        return result.ec == std::errc{} && result.ptr == end && (bits == 64 || n < (u64{1} << bits));
    }

    /** @brief Parse a complete decimal literal. Reject values that overflow or underflow to zero. */
    template<typename T>
    bool parse_number(const Text& text, T& out) {
        const char* end = text.data() + text.size();
        if constexpr (std::is_integral_v<T>) {
            const auto result = std::from_chars(text.data(), end, out);
            return result.ec == std::errc{} && result.ptr == end;
        } else {
            if (text.empty() || text.find_first_not_of("0123456789.eE+-") != Text::npos) {
                return false;
            }

            char* parsed = nullptr;
            if constexpr (std::is_same_v<T, f32>) {
                out = std::strtof(text.c_str(), &parsed);
            } else {
                out = std::strtod(text.c_str(), &parsed);
            }

            const bool is_zero = text.find_first_of("123456789") >= text.find_first_of("eE");
            return parsed == end && std::isfinite(out) && (out != 0 || is_zero);
        }
    }

    /** @brief Check limits and default in the declared type, because f64 cannot represent all 64-bit integers. */
    template<typename T>
    bool has_valid_limits(const Attributes& attrs, const Text& type, const Text& value) {
        const auto parse = [&](const Text& text, T& out) {
            if constexpr (std::is_integral_v<T>) {
                if (!is_integer(text, type)) {
                    return false;
                }
            }

            return parse_number(text, out);
        };

        T low  = std::numeric_limits<T>::lowest();
        T high = std::numeric_limits<T>::max();
        if (attrs.contains("range")) {
            const auto& args = attrs.at("range");
            if (attrs.contains("min") || attrs.contains("max") || !parse(args[0], low) || !parse(args[1], high)) {
                return false;
            }
        }

        if (attrs.contains("min") && !parse(attrs.at("min")[0], low)) {
            return false;
        }

        if (attrs.contains("max") && !parse(attrs.at("max")[0], high)) {
            return false;
        }

        T step{};
        if (attrs.contains("step") && (!parse(attrs.at("step")[0], step) || step <= 0)) {
            return false;
        }

        T initial{};
        return (value.empty() || parse(value, initial)) && initial >= low && initial <= high;
    }

    /** @brief Return the most numbers in the default of a math type, or zero if the type cannot have one. */
    inline u32 get_list_size(const Text& type) {
        return type == "Vec2" ? 2 : type == "Vec3" ? 3 : type == "Vec4" || type == "Color" ? 4 : 0;
    }

    /** @brief Split the default of a math type into its numbers. */
    inline std::vector<Text> split_list(const Text& value) {
        std::vector<Text> numbers;
        for (usize begin = 1; begin < value.size();) {
            const usize end = std::min(value.find(',', begin), value.size() - 1);
            numbers.push_back(value.substr(begin, end - begin));
            begin = end + 1;
        }

        return numbers;
    }

    /** @brief Check for a number without superfluous zeros, which also rules out octal literals. */
    inline bool is_float_literal(const Text& value) {
        const usize first = value.starts_with('-') ? 1 : 0;
        return value.size() <= first + 1 || value[first] != '0'
               || !std::isdigit(static_cast<unsigned char>(value[first + 1]));
    }

    /** @brief Check the limits of a math type and each number of its default. */
    inline bool has_valid_list(const Attributes& attrs, const Text& type, const Text& value) {
        // Without a default, the limits must be valid, but zero does not have to fit.
        if (value.empty()) {
            const char* const limit = attrs.contains("range") ? "range" : attrs.contains("min") ? "min" : "max";
            return has_valid_limits<f32>(attrs, "f32", attrs.contains(limit) ? attrs.at(limit)[0] : "0");
        }

        const auto numbers = split_list(value);
        const u32  size    = get_list_size(type);
        return value.front() == '[' && (numbers.size() == size || (type == "Color" && numbers.size() + 1 == size))
               && std::all_of(numbers.begin(), numbers.end(), [&](const Text& number) {
                      return !number.empty() && is_float_literal(number) && has_valid_limits<f32>(attrs, "f32", number);
                  });
    }

    /** @brief Return the bytes of a string token without quotes and escapes. */
    inline usize get_string_size(const Text& value) {
        usize bytes = 0;
        for (usize i = 1; i + 1 < value.size(); ++i) {
            if (value[i] == '\\') {
                ++i;
            }

            ++bytes;
        }

        return bytes;
    }

    /** @brief Whether the debug UI can change the value. It steps through numbers between two limits. */
    inline bool fits_live(const Shape& shape, const Attributes& attrs) {
        return shape.name != "string"
               && (shape.name == "bool" || !shape.target.empty() || attrs.contains("range")
                   || (attrs.contains("min") && attrs.contains("max")));
    }

    /** @brief Check the attributes of a field and its default against their limits. */
    inline bool has_valid_attributes(const Attributes& attrs, const Text& type, const Text& value) {
        const bool numeric = get_integer_size(type) || type == "f32" || type == "f64";
        const bool has_unit =
            numeric || type == "Vec2" || type == "Vec3" || type == "Vec4" || type == "Color" || type == "ColorSrgb8";
        for (const auto& [key, args] : attrs) {
            if (key == "was" || key == "category" || key == "name" || key == "unit") {
                if (args.size() != 1 || !is_quoted(args[0]) || args[0].size() == 2 || (key == "unit" && !has_unit)) {
                    return false;
                }
            } else if (key == "min" || key == "max" || key == "step" || key == "range") {
                if ((!numeric && !get_list_size(type)) || args.size() != (key == "range" ? 2u : 1u)) {
                    return false;
                }
            } else if (key == "max_length") {
                if ((type != "array" && type != "string") || args.size() != 1 || !is_integer(args[0], "u32")) {
                    return false;
                }

                u32 limit{};
                std::from_chars(args[0].data(), args[0].data() + args[0].size(), limit);
                if (type == "string" && get_string_size(value) > limit) {
                    return false;
                }
            } else if (!args.empty()
                       || !(
                           key == "hidden" || key == "editor_only" || key == "user" || key == "live" || key == "save"
                           || (key == "on_demand" && type == "ref" && !attrs.contains("editor_only"))
                           || (key == "multiline" && type == "string")
                           || (key == "required"
                               && (type == "ref" || type == "optional" || type == "entity" || type == "object"
                                   || type == "uuid" || type == "string" || type == "array"))
                       )) {
                return false;
            }
        }

        if (get_list_size(type)) {
            return has_valid_list(attrs, type, value);
        }

        if (!numeric) {
            return true;
        }

        if (type == "f32") {
            return has_valid_limits<f32>(attrs, type, value);
        }

        if (type == "f64") {
            return has_valid_limits<f64>(attrs, type, value);
        }

        return type.front() == 'i' ? has_valid_limits<i64>(attrs, type, value)
                                   : has_valid_limits<u64>(attrs, type, value);
    }

    /** @brief Resolves names and computes the layout of all types of a module. */
    struct Resolver {
        std::set<Text>                 sections; ///< Settings sections in use.
        std::map<Text, Decl>           types;    ///< Types by full name.
        std::map<Text, std::set<Text>> imports;  ///< Directly imported files by importing file.
        std::vector<Decl*>             sorted;   ///< Types after those they contain.
        Text                           error;    ///< First error with its location. Empty on success.

        /** @brief Find a type visible in the owner's file. Return null if it is missing or ambiguous. */
        Decl* lookup(const Decl& owner, const Text& name) {
            auto it = types.find(name.find('.') == Text::npos ? owner.space + "." + name : name);
            if (it != types.end() && (it->second.file == owner.file || imports[owner.file].contains(it->second.file))) {
                return &it->second;
            }

            Decl* found = nullptr;
            for (auto& [key, d] : types) {
                if (d.name == name && imports[owner.file].contains(d.file)) {
                    if (found) {
                        return nullptr;
                    }

                    found = &d;
                }
            }

            return found;
        }

        /** @brief Complete a field type and check its default. */
        bool resolve(Decl& owner, Shape& s, const Text& value) {
            static const std::map<Text, u32> s_math_sizes = {
                {"Vec2", 8},
                {"Vec3", 12},
                {"Vec4", 16},
                {"Quat", 16},
                {"Transform", 40},
                {"Color", 16},
                {"Mat3", 36},
                {"Mat4", 64},
                {"Affine3", 48},
                {"EulerAngles", 12},
                {"ColorSrgb8", 4}
            };

            const auto& n = s.name;
            s.signature   = n;
            s.cooked      = n == "bool" ? n : "::wmoge::" + n;
            if (get_integer_size(n) || n == "bool" || n == "f32" || n == "f64") {
                s.size = s.alignment = get_integer_size(n) ? get_integer_size(n) : n == "bool" ? 1 : n == "f32" ? 4 : 8;
                if ((n == "f32" || n == "f64") && !is_float_literal(value)) {
                    return false;
                }

                if (n == "bool" && !value.empty() && value != "true" && value != "false") {
                    return false;
                }
            } else if (n.size() == 5 && n.starts_with("Vec") && n[3] >= '2' && n[3] <= '4'
                       && (n[4] == 'd' || n[4] == 'i' || n[4] == 'u')) {
                s.alignment = n[4] == 'd' ? 8 : 4;
                s.size      = s.alignment * static_cast<unsigned>(n[3] - '0');
                if (!value.empty()) {
                    return false;
                }
            } else if (s_math_sizes.contains(n)) {
                s.size      = s_math_sizes.at(n);
                s.alignment = n == "ColorSrgb8" ? 1 : 4;
                if (!value.empty() && !get_list_size(n)) {
                    return false;
                }
            } else if (n == "string_id" || n == "string") {
                if (!value.empty() && !is_quoted(value)) {
                    return false;
                }

                s.size = 8;
                if (s.count) {
                    if (!owner.attributes.contains("settings")) {
                        return false;
                    }

                    if (get_string_size(value) > s.count) {
                        return false;
                    }

                    s.signature = "string<" + std::to_string(s.count) + ">";
                    s.kind      = "FixedString";
                    s.cooked    = "::wmoge::FixedString<" + std::to_string(s.count) + ">";
                    s.size      = align_up(8 + s.count + 1, 8);
                    s.alignment = 8;
                } else if (n == "string_id") {
                    s.cooked    = "::wmoge::StringId";
                    s.source    = "std::string";
                    s.alignment = 8;
                } else {
                    s.kind      = "Array";
                    s.cooked    = "::wmoge::schema::CookedString";
                    s.source    = "std::string";
                    s.dynamic   = true;
                    s.alignment = 4;
                    Shape ch;
                    ch.size = ch.alignment = 1;
                    s.args.push_back(ch);
                }
            } else if (n == "object" || n == "uuid") {
                if (!value.empty()) {
                    return false;
                }

                s.cooked    = n == "uuid" ? "::wmoge::Uuid" : "::wmoge::schema::ObjectId";
                s.size      = 16;
                s.alignment = 1;
            } else if (n == "ref" || n == "entity") {
                if (!value.empty()) {
                    return false;
                }

                s.size      = 8;
                s.alignment = 4;
                if (n == "entity") {
                    s.contains_entities = true;
                    s.kind              = "Entity";
                    s.cooked            = "::wmoge::schema::EntityRef";
                    s.source            = "::wmoge::Uuid";
                } else {
                    auto* target = lookup(owner, s.args.front().name);
                    if (!target || target->kind != "asset") {
                        return false;
                    }

                    s.kind   = "Asset";
                    s.target = target->get_full_name();
                    s.signature += "<" + s.target + ">";
                    s.cooked              = "::wmoge::schema::AssetRef<::" + to_cpp_name(s.target) + ">";
                    s.source              = "::wmoge::schema::AssetRefSource<::" + to_cpp_name(s.target) + ">";
                    s.contains_asset_refs = true;
                    s.args.clear();
                }
            } else if (n == "array" || n == "optional") {
                Shape& child = s.args.front();
                if (!value.empty() || (n == "array" && child.name == "array") || !resolve(owner, child, {})) {
                    return false;
                }

                s.signature += "<" + child.signature + (s.count ? "," + std::to_string(s.count) : "") + ">";
                s.dynamic             = child.dynamic;
                s.contains_asset_refs = child.contains_asset_refs;
                s.contains_entities   = child.contains_entities;
                s.alignment           = child.alignment;
                if (n == "optional") {
                    s.kind   = "Optional";
                    s.size   = align_up(child.size + 1, s.alignment);
                    s.cooked = "::wmoge::schema::Optional<" + child.cooked + ">";
                    if (child.source != child.cooked) {
                        s.source = "std::optional<" + child.source + ">";
                    }
                } else if (s.count) {
                    if (s.count > MAX_TYPE_SIZE / child.size) {
                        return false;
                    }

                    s.kind      = "Fixed";
                    s.size      = s.count * child.size;
                    auto suffix = ", " + std::to_string(s.count) + ">";
                    s.cooked    = "std::array<" + child.cooked + suffix;
                    s.source    = "std::array<" + child.source + suffix;
                } else {
                    s.kind      = "Array";
                    s.size      = 8;
                    s.alignment = 4;
                    s.dynamic   = true;
                    s.cooked    = "::wmoge::schema::CookedArray<" + child.cooked + ">";
                    s.source    = "std::vector<" + child.source + ">";
                }
            } else {
                Decl* d = lookup(owner, n);
                if (!d || d->kind == "asset" || d->attributes.contains("settings") || !layout(*d)) {
                    return false;
                }

                s.size                = d->size;
                s.alignment           = d->alignment;
                s.dynamic             = d->dynamic;
                s.contains_asset_refs = d->contains_asset_refs;
                s.contains_entities   = d->contains_entities;
                s.target              = d->get_full_name();
                s.signature           = s.target + "#" + std::to_string(d->hash);
                s.cooked              = "::" + to_cpp_name(s.target);
                if (d->split) {
                    s.source = s.cooked + "Source";
                }

                if (!d->is_enumeration()) {
                    s.kind = "Record";
                }

                if (!value.empty()
                    && (!d->is_enumeration()
                        || std::none_of(d->members.begin(), d->members.end(), [&](const Member& m) {
                               return m.name == value;
                           }))) {
                    return false;
                }
            }

            if (s.source.empty()) {
                s.source = s.cooked;
            }

            return true;
        }

        /** @brief Compute layout and hash of a type after those it contains. */
        bool layout(Decl& d) {
            if (d.hash) {
                return true;
            }

            if (d.busy) {
                error = d.location + ": recursive type " + d.get_full_name();
                return false;
            }

            d.busy               = true;
            Text       signature = d.kind + " " + d.get_full_name() + ":" + d.base;
            const bool settings  = d.attributes.contains("settings");
            if (settings) {
                const auto& args = d.attributes.at("settings");
                if (d.kind != "struct" || args.size() != 1 || !is_quoted(args.front()) || args.front().size() <= 2
                    || args.front().find_first_of(" \\=#") != Text::npos || !sections.insert(args.front()).second) {
                    error = d.location + ": invalid or duplicate settings section";
                    return false;
                }
            }

            for (const auto& [key, args] : d.attributes) {
                if (key == "settings") {
                    continue;
                }

                if (key != "was" || args.size() != 1 || !is_quoted(args.front())) {
                    return false;
                }
            }

            if (d.is_enumeration()) {
                d.size = d.alignment = get_integer_size(d.base);
                if (!d.size || d.members.empty() || (d.kind == "flags" && d.base.front() != 'u')) {
                    return false;
                }

                u64           next     = d.kind == "flags" ? 1 : 0;
                bool          overflow = false;
                std::set<u64> seen;
                for (auto& m : d.members) {
                    if (m.value.empty()) {
                        if (overflow) {
                            return false;
                        }

                        m.value = d.base.front() == 'i' ? std::to_string(static_cast<i64>(next)) : std::to_string(next);
                    }

                    if (!is_integer(m.value, d.base)) {
                        return false;
                    }

                    if (m.value.front() == '-') {
                        i64 v{};
                        std::from_chars(m.value.data(), m.value.data() + m.value.size(), v);
                        next = static_cast<u64>(v);
                    } else {
                        std::from_chars(m.value.data(), m.value.data() + m.value.size(), next);
                    }

                    if (!seen.insert(next).second || (d.kind == "flags" && !std::has_single_bit(next))) {
                        return false;
                    }

                    signature += ";" + m.name + "=" + m.value;
                    overflow = d.kind == "flags"       ? next == (u64{1} << 63)
                               : d.base.front() == 'i' ? next == static_cast<u64>(std::numeric_limits<i64>::max())
                                                       : next == std::numeric_limits<u64>::max();
                    next     = d.kind == "flags" ? next << 1 : next + 1;
                }
            } else {
                for (auto& m : d.members) {
                    auto& s      = m.shape;
                    bool  editor = m.attributes.contains("editor_only");
                    bool  save   = m.attributes.contains("save");
                    if (!resolve(d, s, m.value) || !has_valid_attributes(m.attributes, s.name, m.value)
                        || (!settings && (m.attributes.contains("user") || m.attributes.contains("live")))
                        || (m.attributes.contains("live") && !fits_live(s, m.attributes))
                        || (save && (editor || settings || d.kind == "asset" || s.contains_entities))
                        || (settings
                            && (editor
                                || !(
                                    get_integer_size(s.name) || s.name == "bool" || s.name == "f32" || s.name == "f64"
                                    || (s.name == "string" && s.count)
                                    || (!s.target.empty() && types.at(s.target).kind == "enum")
                                )))
                        || (d.kind == "component" && (editor || s.dynamic))) {
                        if (error.empty()) {
                            error = m.location + ": invalid type, default or attributes for " + m.name + " (" + s.name
                                    + ")";
                        }

                        return false;
                    }

                    d.split |= editor || s.cooked != s.source;
                    d.contains_asset_refs |= s.contains_asset_refs;
                    d.contains_entities |= s.contains_entities;
                    d.dynamic |= editor || s.dynamic;
                    if (!editor) {
                        d.order.push_back(&m);
                    }
                }

                std::stable_sort(d.order.begin(), d.order.end(), [](auto* a, auto* b) {
                    return a->shape.alignment > b->shape.alignment;
                });
                for (auto* m : d.order) {
                    auto& s     = m->shape;
                    d.alignment = std::max(d.alignment, s.alignment);
                    m->offset   = align_up(d.size, s.alignment);
                    if (m->offset > MAX_TYPE_SIZE || s.size > MAX_TYPE_SIZE - m->offset) {
                        return false;
                    }

                    d.size = m->offset + s.size;
                    signature += ";" + m->name + ":" + s.signature + "@" + std::to_string(m->offset);
                }

                d.size = align_up(std::max(1u, d.size), d.alignment);
            }

            d.hash = hash_text(signature + ";" + std::to_string(d.size) + "/" + std::to_string(d.alignment));
            sorted.push_back(&d);
            return true;
        }
    };

} // namespace wmoge::schema_tools::detail
