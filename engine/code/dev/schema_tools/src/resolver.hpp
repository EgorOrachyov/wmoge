// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "parser.hpp"
#include <bit>
#include <limits>
#include <type_traits>

namespace wmoge::schema_tools::detail {
    inline u64 hash_text(const Text& text) {
        u64 h = 14695981039346656037ull;
        for (char c : text) {
            h = (h ^ static_cast<u8>(c)) * 1099511628211ull;
        }
        return text.empty() ? 0 : h;
    }

    inline Text cpp(Text s) {
        for (usize i = 0; (i = s.find('.', i)) != Text::npos; i += 2) {
            s.replace(i, 1, "::");
        }
        return s;
    }

    inline unsigned aligned(unsigned n, unsigned a) {
        return (n + a - 1) & ~(a - 1);
    }

    inline unsigned width(const Text& s) {
        if (s.size() < 2 || (s[0] != 'u' && s[0] != 'i')) {
            return 0;
        }
        const auto bits = s.substr(1);
        return bits == "8" ? 1 : bits == "16" ? 2 : bits == "32" ? 4 : bits == "64" ? 8 : 0;
    }

    inline bool integer(const Text& text, const Text& type) {
        const auto  bits  = width(type) * 8;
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

    // Compare using the declared representation. A double cannot distinguish adjacent 64-bit integers.
    template<typename T>
    bool valid_limits(const Attributes& attrs, const Text& type, const Text& value) {
        auto parse = [&](const Text& text, T& out) {
            if constexpr (std::is_integral_v<T>) {
                if (!integer(text, type)) {
                    return false;
                }
            }
            const auto end    = text.data() + text.size();
            const auto result = std::from_chars(text.data(), end, out);
            if constexpr (std::is_floating_point_v<T>) {
                if (!std::isfinite(out)) {
                    return false;
                }
            }
            return result.ec == std::errc{} && result.ptr == end;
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

    inline usize string_bytes(const Text& value) {
        usize bytes = 0;
        for (usize i = 1; i + 1 < value.size(); ++i) {
            if (value[i] == '\\') {
                ++i;
            }
            ++bytes;
        }
        return bytes;
    }

    inline bool valid_attributes(const Attributes& attrs, const Text& type, const Text& value) {
        const bool numeric = width(type) || type == "f32" || type == "f64";
        for (const auto& [key, args] : attrs) {
            if (key == "was" || key == "category" || key == "name" || key == "unit") {
                if (args.size() != 1 || !is_quoted(args[0]) || args[0].size() == 2 || (key == "unit" && !numeric)) {
                    return false;
                }
            } else if (key == "min" || key == "max" || key == "step" || key == "range") {
                if (!numeric || args.size() != (key == "range" ? 2u : 1u)) {
                    return false;
                }
            } else if (key == "max_length") {
                if ((type != "array" && type != "string") || args.size() != 1 || !integer(args[0], "u32")) {
                    return false;
                }
                u32 limit{};
                std::from_chars(args[0].data(), args[0].data() + args[0].size(), limit);
                if (type == "string" && string_bytes(value) > limit) {
                    return false;
                }
            } else if (!args.empty()
                       || !(
                           key == "hidden" || key == "editor_only" || key == "user"
                           || (key == "on_demand" && type == "ref" && !attrs.contains("editor_only"))
                           || (key == "multiline" && type == "string")
                           || (key == "required"
                               && (type == "ref" || type == "optional" || type == "entity" || type == "string"
                                   || type == "array"))
                       )) {
                return false;
            }
        }
        if (!numeric) {
            return true;
        }
        if (type == "f32") {
            return valid_limits<f32>(attrs, type, value);
        }
        if (type == "f64") {
            return valid_limits<f64>(attrs, type, value);
        }
        return type.front() == 'i' ? valid_limits<i64>(attrs, type, value) : valid_limits<u64>(attrs, type, value);
    }

    struct Resolver {
        std::set<Text>                 sections;
        std::map<Text, Decl>           types;
        std::map<Text, std::set<Text>> imports;
        std::vector<Decl*>             sorted;
        Text                           error;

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

        bool resolve(Decl& owner, Shape& s, const Text& value) {
            static const std::map<Text, unsigned> math_sizes = {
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
            if (width(n) || n == "bool" || n == "f32" || n == "f64") {
                s.size = s.alignment = width(n) ? width(n) : n == "bool" ? 1 : n == "f32" ? 4 : 8;
                if ((n == "f32" || n == "f64") && !value.empty()) {
                    const usize first = value.starts_with('-') ? 1 : 0;
                    if (value.size() > first + 1 && value[first] == '0'
                        && std::isdigit(static_cast<unsigned char>(value[first + 1]))) {
                        return false;
                    }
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
            } else if (math_sizes.contains(n)) {
                s.size      = math_sizes.at(n);
                s.alignment = n == "ColorSrgb8" ? 1 : 4;
                if (!value.empty()) {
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
                    if (string_bytes(value) > s.count) {
                        return false;
                    }
                    s.signature = "string<" + std::to_string(s.count) + ">";
                    s.kind      = "FixedString";
                    s.cooked    = "::wmoge::FixedString<" + std::to_string(s.count) + ">";
                    s.size      = aligned(8 + s.count + 1, 8);
                    s.alignment = 8;
                } else if (n == "string_id") {
                    s.cooked    = "::wmoge::StringId";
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
            } else if (n == "ref" || n == "entity") {
                if (!value.empty()) {
                    return false;
                }
                s.size      = 8;
                s.alignment = 4;
                if (n == "entity") {
                    s.kind   = "Entity";
                    s.cooked = "::wmoge::schema::EntityRef";
                    s.source = "::wmoge::Uuid";
                } else {
                    auto* target = lookup(owner, s.args.front().name);
                    if (!target || target->kind != "asset") {
                        return false;
                    }
                    s.kind   = "Asset";
                    s.target = target->full();
                    s.signature += "<" + s.target + ">";
                    s.cooked              = "::wmoge::schema::AssetRef<::" + cpp(s.target) + ">";
                    s.source              = "::wmoge::schema::AssetRefSource<::" + cpp(s.target) + ">";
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
                s.alignment           = child.alignment;
                if (n == "optional") {
                    s.kind   = "Optional";
                    s.size   = aligned(child.size + 1, s.alignment);
                    s.cooked = "::wmoge::schema::Optional<" + child.cooked + ">";
                    if (child.source != child.cooked) {
                        s.source = "std::optional<" + child.source + ">";
                    }
                } else if (s.count) {
                    if (s.count > 0x7fffffffu / child.size) {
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
                s.target              = d->full();
                s.signature           = s.target + "#" + std::to_string(d->hash);
                s.cooked              = "::" + cpp(s.target);
                if (d->split) {
                    s.source = s.cooked + "Source";
                }
                if (!d->enumeration()) {
                    s.kind = "Record";
                }
                if (!value.empty()
                    && (!d->enumeration() || std::none_of(d->members.begin(), d->members.end(), [&](const Member& m) {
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

        bool layout(Decl& d) {
            if (d.hash) {
                return true;
            }
            if (d.busy) {
                error = d.location + ": recursive type " + d.full();
                return false;
            }
            d.busy               = true;
            Text       signature = d.kind + " " + d.full() + ":" + d.base;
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
            if (d.enumeration()) {
                d.size = d.alignment = width(d.base);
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
                    if (!integer(m.value, d.base)) {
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
                               : d.base.front() == 'i' ? next == INT64_MAX
                                                       : next == UINT64_MAX;
                    next     = d.kind == "flags" ? next << 1 : next + 1;
                }
            } else {
                for (auto& m : d.members) {
                    auto& s      = m.shape;
                    bool  editor = m.attributes.contains("editor_only");
                    if (!resolve(d, s, m.value) || !valid_attributes(m.attributes, s.name, m.value)
                        || (!settings && m.attributes.contains("user"))
                        || (settings
                            && (editor
                                || !(
                                    width(s.name) || s.name == "bool" || s.name == "f32" || s.name == "f64"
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
                    m->offset   = aligned(d.size, s.alignment);
                    if (m->offset > 0x7fffffffu || s.size > 0x7fffffffu - m->offset) {
                        return false;
                    }
                    d.size = m->offset + s.size;
                    signature += ";" + m->name + ":" + s.signature + "@" + std::to_string(m->offset);
                }
                d.size = aligned(std::max(1u, d.size), d.alignment);
            }
            d.hash = hash_text(signature + ";" + std::to_string(d.size) + "/" + std::to_string(d.alignment));
            sorted.push_back(&d);
            return true;
        }
    };
} // namespace wmoge::schema_tools::detail
