// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "resolver_internal.hpp"

#include <wmoge/core/types.hpp>

#include <algorithm>
#include <sstream>

namespace wmoge::schema_tools::detail {

    /** @brief Convert text to a C++ string literal. */
    inline Text quote(const Text& s) {
        Text result = "\"";
        for (char c : s) {
            if (c == '\n') {
                result += "\\n";
                continue;
            }

            if (c == '"' || c == '\\') {
                result += '\\';
            }

            result += c;
        }

        return result + '"';
    }

    /** @brief Format attributes as written in a schema. */
    inline Text attributes(const Attributes& attrs) {
        Text out;
        for (const auto& [key, args] : attrs) {
            if (!out.empty()) {
                out += ", ";
            }

            out += key;
            if (!args.empty()) {
                out += '(';
                for (usize i = 0; i < args.size(); ++i) {
                    if (i) {
                        out += ", ";
                    }

                    out += args[i];
                }

                out += ')';
            }
        }

        return out;
    }

    /** @brief Convert documentation to C++ comment lines. */
    inline Text comment(const Text& docs, const Text& indent = {}) {
        std::istringstream input(docs);
        Text               line, out;
        while (std::getline(input, line)) {
            if (line.ends_with('\\')) {
                line += ".";
            }

            out += indent + "///" + line + "\n";
        }

        return out;
    }

    /** @brief Format a field type with full names. */
    inline Text field_type(const Shape& s) {
        if (s.name == "string" && s.count) {
            return s.signature;
        }

        if (s.name == "array" || s.name == "optional") {
            return s.name + "<" + field_type(s.args.front()) + (s.count ? ", " + std::to_string(s.count) : "") + ">";
        }

        if (s.name == "ref") {
            return "ref<" + s.target + ">";
        }

        return s.target.empty() ? s.name : s.target;
    }

    /** @brief Format the default of a field as a C++ initializer. */
    inline Text literal(const Member& m, bool source) {
        auto v = m.value;
        if (v.empty()) {
            return "{}";
        }

        const auto& s = m.shape;
        if (!s.target.empty()) {
            v = s.cooked + "::" + v;
        } else if (s.name == "string_id") {
            v = "::wmoge::StringId::from_string(" + v + ")";
        } else if (s.name == "string" && s.count) {
            return "{" + v + "}";
        } else if (s.name == "string" && !source) {
            return "{}";
        } else if (s.name == "f32" || s.name == "f64") {
            if (v.find_first_of(".eE") == Text::npos) {
                v += ".0";
            }

            if (s.name == "f32") {
                v = "static_cast<float>(" + v + ")";
            }
        } else if (s.name == "u64") {
            v += "ULL";
        } else if (s.name == "i64" && v == "-9223372036854775808") {
            v = "(-9223372036854775807LL - 1)";
        }

        return " = " + v;
    }

    /** @brief Writes the generated C++ of one schema file. */
    struct Generator {
        std::ostringstream   runtime;    ///< Header of the cooked types.
        std::ostringstream   source;     ///< Header of the editable types.
        std::ostringstream   tables;     ///< Source file of the loading tables.
        std::ostringstream   metadata;   ///< Descriptions, appended to the editable header.
        std::map<Text, Text> records;    ///< Field tables by full type name.
        usize                serial = 0; ///< Suffix of the next generated name.

        /** @brief Format a loading instruction and write the tables of its children. */
        Text instruction(const Shape& s, u32 offset) {
            Text children = "{}";
            if (!s.args.empty()) {
                auto child = instruction(s.args.front(), 0);
                children   = "element_" + std::to_string(serial++);
                tables << "constexpr Field " << children << "[] = {" << child << "};\n";
            } else if (s.kind == "Record") {
                children = records.at(s.target);
            }

            return "{Kind::" + s.kind + ", " + std::to_string(offset) + ", " + std::to_string(s.size) + ", "
                   + std::to_string(s.alignment) + ", " + std::to_string(s.count) + ", StringId::from_hash("
                   + std::to_string(hash_text(s.target)) + "ULL), " + children + "}";
        }

        /** @brief Write the cooked or editable C++ type. */
        void emit_record(const Decl& d, bool editable) {
            auto&      out  = editable ? source : runtime;
            const auto name = editable ? d.get_source_name() : d.get_cooked_name();
            out << "namespace " << to_cpp_name(d.space) << " {\n" << comment(d.docs);
            if (d.is_enumeration()) {
                out << "enum class " << d.name << " : ::wmoge::" << d.base << " {\n";
                for (const auto& m : d.members) {
                    out << comment(m.docs, "    ") << "    " << m.name << " = "
                        << (m.value == "-9223372036854775808" ? "(-9223372036854775807LL - 1)" : m.value)
                        << (d.base == "u64" ? "ULL" : "") << ",\n";
                }
            } else {
                out << "struct " << name << " {\n";
                if (editable) {
                    for (const auto& m : d.members) {
                        out << comment(m.docs, "    ") << "    " << m.shape.source << " " << m.name << literal(m, true)
                            << ";\n";
                    }
                } else {
                    u32 end = 0;
                    for (auto* m : d.order) {
                        out << comment(m->docs, "    ") << "    " << m->shape.cooked << " " << m->name
                            << literal(*m, false) << ";\n";
                        end = m->offset + m->shape.size;
                    }

                    if (end < d.size) {
                        out << "    ::wmoge::byte _padding[" << d.size - end << "]{};\n";
                    }
                }
            }

            out << "};\n";
            if (!editable) {
                out << "static_assert(sizeof(" << name << ") == " << d.size << " && alignof(" << name
                    << ") == " << d.alignment << " && std::is_trivially_copyable_v<" << name << ">);\n";
                for (auto* m : d.order) {
                    out << "static_assert(offsetof(" << name << ", " << m->name << ") == " << m->offset << ");\n";
                }
            }

            out << "}\n\n";
        }

        /** @brief Write the settings table of a type and return its address, or null for other types. */
        Text emit_settings(const Decl& d, const Text& id, const std::map<Text, Decl>& declarations) {
            if (!d.attributes.contains("settings")) {
                return "nullptr";
            }

            std::ostringstream fields;
            for (const auto& m : d.members) {
                const auto& s      = m.shape;
                Text        values = "{}";
                Text        type   = s.name;
                if (!s.target.empty()) {
                    const auto& enumeration = declarations.at(s.target);
                    type                    = enumeration.base;
                    values                  = "values_" + id + "_" + m.name;
                    tables << "constexpr EnumValue " << values << "[] = {\n";
                    for (const auto& item : enumeration.members) {
                        tables << "    {" << quote(item.name) << ", " << quote(item.value) << "},\n";
                    }

                    tables << "};\n";
                }

                Text        low, high;
                const auto& attrs = m.attributes;
                if (attrs.contains("range")) {
                    low  = attrs.at("range")[0];
                    high = attrs.at("range")[1];
                }

                if (attrs.contains("min")) {
                    low = attrs.at("min")[0];
                }

                if (attrs.contains("max")) {
                    high = attrs.at("max")[0];
                }

                if (attrs.contains("max_length")) {
                    high = attrs.at("max_length")[0];
                }

                fields << "    {" << quote(m.name) << ", " << quote(type) << ", " << m.offset << ", " << quote(low)
                       << ", " << quote(high) << ", " << s.count << ", " << (attrs.contains("user") ? "true" : "false")
                       << ", " << values << "},\n";
            }

            if (!d.members.empty()) {
                tables << "constexpr Setting options_" << id << "[] = {\n" << fields.str() << "};\n";
            }

            tables << "constexpr SettingsTable settings_" << id << " = {" << d.attributes.at("settings")[0] << ", "
                   << (d.members.empty() ? "{}" : "options_" + id)
                   << ", [](void* storage) noexcept { std::construct_at(static_cast<::"
                   << to_cpp_name(d.get_full_name()) << "*>(storage)); }};\n";
            return "&settings_" + id;
        }

        /** @brief Generate all three files of one schema. Types must follow those they contain. */
        void generate(
            const Text&                     module,
            const Resolver&                 resolver,
            const Text&                     stem,
            const Text&                     scope,
            const std::vector<const Decl*>& types,
            const std::set<Text>&           imports
        ) {
            const Text prefix  = "<wmoge/" + module + "/";
            const Text include = prefix + stem + ".generated.hpp>";
            runtime << "#pragma once\n#include <wmoge/schema/schema.hpp>\n#include "
                       "<wmoge/core/fixed_string.hpp>\n#include <wmoge/math/affine.hpp>\n#include "
                       "<wmoge/math/transform.hpp>\n#include <wmoge/math/color.hpp>\n#include <array>\n#include "
                       "<cstddef>\n#include <type_traits>\n\n";
            source << "#pragma once\n#include <wmoge/core/config.hpp>\n#if WG_ENABLE_NON_RETAIL\n#include " << include
                   << "\n#include <wmoge/schema_tools/description.hpp>\n#include <cstddef>\n#include "
                      "<optional>\n#include <string>\n#include <vector>\n\n";
            for (const auto& dependency : imports) {
                runtime << "#include " << prefix << dependency << ".generated.hpp>\n";
                source << "#include " << prefix << dependency << "_source.generated.hpp>\n";
            }

            if (types.empty()) {
                source << "#endif\n";
                tables << "#include " << include << "\n";
                return;
            }

            const bool has_settings = std::any_of(types.begin(), types.end(), [](const Decl* d) {
                return d->attributes.contains("settings");
            });

            tables << "#include " << include << "\n"
                   << (has_settings ? "#include <memory>\n" : "") << "\nnamespace wmoge::schema {\nnamespace " << scope
                   << " {\n";
            metadata << "namespace wmoge::schema_tools::" << scope << " {\n";
            std::ostringstream entries, descriptions, accessors;
            usize              index = 0;
            for (auto* d : types) {
                if (d->kind == "asset") {
                    runtime << "namespace " << to_cpp_name(d->space) << " { class " << d->name << "; }\n";
                }
            }

            for (const auto* d : types) {
                emit_record(*d, false);
                if (d->split) {
                    emit_record(*d, true);
                } else if (d->kind == "asset") {
                    source << "namespace " << to_cpp_name(d->space) << " { using " << d->get_source_name() << " = "
                           << d->get_cooked_name() << "; }\n";
                }

                const auto         id      = std::to_string(serial++);
                const Text         record  = d->order.empty() ? "{}" : "fields_" + d->name;
                const Text         members = d->members.empty() ? "{}" : "members_" + id;
                std::ostringstream fields;
                for (auto* m : d->order) {
                    fields << "    " << instruction(m->shape, m->offset) << ",\n";
                }

                if (!d->order.empty()) {
                    runtime << "namespace wmoge::schema::" << scope << " { extern const Field " << record << "["
                            << d->order.size() << "]; }\n";
                    tables << "extern constexpr Field " << record << "[] = {\n" << fields.str() << "};\n";
                }

                records.emplace(d->get_full_name(), record);
                const Text settings = emit_settings(*d, id, resolver.types);
                const Text accessor =
                    "const Type& type_of<::" + to_cpp_name(d->space) + "::" + d->get_cooked_name() + ">() noexcept";
                runtime << "namespace wmoge::schema { template<> WG_SCHEMA_EXPORT " << accessor << "; }\n";
                accessors << "template<> " << accessor << " { return " << scope << "::types[" << index++ << "]; }\n";
                entries << "    {StringId::from_hash(" << hash_text(d->get_full_name()) << "ULL), " << d->hash
                        << "ULL, " << d->size << ", " << d->alignment << ", " << record << ", " << settings << "},\n";
                if (!d->members.empty()) {
                    metadata << "inline constexpr MemberDescription " << members << "[] = {\n";
                    for (const auto& m : d->members) {
                        const auto& s = m.shape;
                        Text offset   = d->is_enumeration() ? "0"
                                                            : "offsetof(::" + to_cpp_name(d->space)
                                                                  + "::" + d->get_source_name() + ", " + m.name + ")";
                        Text ops =
                            s.name == "array" && !s.count ? "&array_ops<" + s.args.front().source + ">" : "nullptr";
                        metadata << "    {" << quote(m.name) << ", "
                                 << quote(d->is_enumeration() ? d->base : field_type(s)) << ", " << quote(m.value)
                                 << ", " << quote(attributes(m.attributes)) << ", " << quote(m.docs) << ", " << offset
                                 << ", " << ops << ", " << (s.contains_asset_refs ? "true" : "false") << ", "
                                 << (m.attributes.contains("editor_only") ? "true" : "false") << ", "
                                 << (m.attributes.contains("on_demand") ? "true" : "false") << "},\n";
                    }

                    metadata << "};\n";
                }

                descriptions << "    {" << quote(d->get_full_name()) << ", " << quote(d->kind) << ", "
                             << quote(attributes(d->attributes)) << ", " << quote(d->docs) << ", " << members << ", "
                             << (d->contains_asset_refs ? "true" : "false") << "},\n";
            }

            const Text function = "register_" + module + "(TypeRegistry& registry) noexcept";
            runtime << "namespace wmoge::schema::" << scope << " { extern const Type types[" << types.size()
                    << "]; }\n";
            runtime << "namespace wmoge::schema { [[nodiscard]] WG_SCHEMA_EXPORT Status " << function << "; }\n";
            tables << "extern constexpr Type types[] = {\n" << entries.str() << "};\n}\n\n" << accessors.str() << "}\n";
            source << metadata.str() << "inline constexpr Description descriptions[] = {\n"
                   << descriptions.str() << "};\n}\n#endif\n";
        }
    };

} // namespace wmoge::schema_tools::detail
