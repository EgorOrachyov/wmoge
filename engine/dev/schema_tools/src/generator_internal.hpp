// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "resolver_internal.hpp"

#include <wmoge/core/types.hpp>

#include <algorithm>
#include <cctype>
#include <sstream>
#include <utility>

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

    /** @brief Return the type of the numbers in a math type. */
    inline Shape get_math_number(const Text& type) {
        Shape number;
        number.name      = type == "ColorSrgb8"                ? "u8"
                           : type.size() < 5 || type[0] != 'V' ? "f32"
                           : type[4] == 'd'                    ? "f64"
                           : type[4] == 'i'                    ? "i32"
                                                               : "u32";
        number.size      = get_integer_size(number.name) ? get_integer_size(number.name) : number.name == "f32" ? 4 : 8;
        number.alignment = number.size;
        number.source    = "::wmoge::" + number.name;
        return number;
    }

    /** @brief Format a number as a C++ literal of `f32`. */
    inline Text to_f32_literal(const Text& number) {
        return number + (number.find_first_of(".eE") == Text::npos ? ".0f" : "f");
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
        } else if (s.name == "string_id" && !source) {
            v = "::wmoge::StringId::from_string(" + v + ")";
        } else if (s.name == "string" && s.count) {
            return "{" + v + "}";
        } else if (s.name == "string" && !source) {
            return "{}";
        } else if (get_list_size(s.name)) {
            Text numbers;
            for (const Text& number : split_list(v)) {
                numbers += (numbers.empty() ? "" : ", ") + to_f32_literal(number);
            }

            v = "{" + numbers + "}";
        } else if (s.name == "f32") {
            v = to_f32_literal(v);
        } else if (s.name == "f64") {
            if (v.find_first_of(".eE") == Text::npos) {
                v += ".0";
            }
        } else if (s.name == "u64") {
            v += "ULL";
        } else if (s.name == "i64" && v == "-9223372036854775808") {
            v = "(-9223372036854775807LL - 1)";
        }

        return " = " + v;
    }

    constexpr usize COLUMN_LIMIT = 120;

    /** @brief Return the spaces of an indentation level. */
    inline Text indent(usize level) {
        return Text(level * 4, ' ');
    }

    /** @brief Extend text with spaces. */
    inline Text pad(const Text& text, usize width) {
        return text + Text(width - text.size(), ' ');
    }

    /** @brief Format a number that has no meaning for readers, such as a hash. */
    inline Text to_hex(u64 value) {
        std::ostringstream out;
        out << "0x" << std::hex << value;
        return out.str();
    }

    /** @brief Line of a struct or enum. */
    struct Line {
        Text docs;
        Text type; ///< Empty for enumerators.
        Text name;
        Text value; ///< Initializer, starting with ` = ` or a brace.
    };

    /** @brief Write lines with aligned names and values. Documentation starts a new group. */
    inline void write_lines(std::ostream& out, const std::vector<Line>& lines, usize level, char end) {
        const auto is_assignment = [](const Line& line) { return line.value.starts_with(" = "); };
        for (usize first = 0, last = 0; first < lines.size(); first = last) {
            usize type_width = 0;
            for (last = first; last < lines.size() && (last == first || lines[last].docs.empty()); ++last) {
                type_width = std::max(type_width, lines[last].type.size());
            }

            out << comment(lines[first].docs, indent(level));
            for (usize i = first; i < last; ++i) {
                usize name_width = lines[i].name.size();
                if (is_assignment(lines[i])) {
                    for (usize k = i; k > first && is_assignment(lines[k - 1]); --k) {
                        name_width = std::max(name_width, lines[k - 1].name.size());
                    }

                    for (usize k = i + 1; k < last && is_assignment(lines[k]); ++k) {
                        name_width = std::max(name_width, lines[k].name.size());
                    }
                }

                out << indent(level) << (type_width ? pad(lines[i].type, type_width) + " " : Text())
                    << pad(lines[i].name, name_width) << lines[i].value << end << "\n";
            }
        }
    }

    /** @brief Designated initializer of a struct. Members with default values are left out. */
    struct Initializer {
        Text                               note; ///< Comment above the initializer. Empty if none.
        std::vector<std::pair<Text, Text>> members;

        void add(const Text& name, const Text& value) { members.emplace_back(name, value); }

        /** @brief Add a member unless its value is empty text. */
        void add_text(const Text& name, const Text& value) {
            if (!value.empty()) {
                add(name, quote(value));
            }
        }

        /** @brief Add a member that is false by default. */
        void add_flag(const Text& name, bool value) {
            if (value) {
                add(name, "true");
            }
        }

        [[nodiscard]] Text format_short() const {
            Text out;
            for (const auto& [name, value] : members) {
                out += (out.empty() ? "{." : ", .") + name + " = " + value;
            }

            return out + "}";
        }

        [[nodiscard]] Text format_long(usize level) const {
            usize width = 0;
            for (const auto& member : members) {
                width = std::max(width, member.first.size());
            }

            Text out = "{\n";
            for (const auto& [name, value] : members) {
                out += indent(level + 1) + "." + pad(name, width) + " = " + value + ",\n";
            }

            return out + indent(level) + "}";
        }
    };

    /** @brief Write a constant array. All elements use one line if they fit. Those with a note decide on their own. */
    inline void write_array(std::ostream& out, const Text& declaration, const std::vector<Initializer>& items) {
        constexpr usize LEVEL  = 2;
        const auto      is_fit = [](const Initializer& item) {
            return indent(LEVEL + 1).size() + item.format_short().size() + 1 <= COLUMN_LIMIT;
        };
        const bool are_short = std::all_of(items.begin(), items.end(), is_fit);
        out << indent(LEVEL) << declaration << "[] = {\n";
        for (const Initializer& item : items) {
            if (!item.note.empty()) {
                out << indent(LEVEL + 1) << "// " << item.note << "\n";
            }

            const bool is_short = item.note.empty() ? are_short : is_fit(item);
            out << indent(LEVEL + 1) << (is_short ? item.format_short() : item.format_long(LEVEL + 1)) << ",\n";
        }

        out << indent(LEVEL) << "};\n\n";
    }

    /** @brief Place of a schema file in the generated code and what it needs from other files. */
    struct Declaration {
        Text                           module;
        Text                           stem;            ///< Path below the schema root without extension.
        Text                           scope;           ///< C++ namespace of the tables.
        Text                           export_macro;    ///< Marks functions that other libraries can use.
        Text                           export_header{}; ///< Header with the macro. Empty if the schema header has it.
        std::set<Text>                 includes{};      ///< Other schemas as module and path without extension.
        std::map<Text, std::set<Text>> classes{};       ///< Referenced assets of other modules by namespace.
    };

    /** @brief Writes the generated C++ of one schema file. */
    struct Generator {
        const Resolver&      resolver;
        std::ostringstream   runtime;   ///< Header of the cooked types.
        std::ostringstream   source;    ///< Header of the editable types.
        std::ostringstream   tables;    ///< Source file of the loading tables.
        std::ostringstream   metadata;  ///< Descriptions, appended to the editable header.
        std::map<Text, Text> records;   ///< Field tables by full type name.
        std::map<Text, Text> described; ///< Names of the value descriptions by schema type.
        std::map<Text, Text> saved;     ///< Names of the descriptions of saved values by schema type.
        std::set<Text>       names;     ///< Names of all generated constants.

        /** @brief Turn text into an identifier that no other constant uses. */
        Text make_name(const Text& prefix, const Text& text) {
            Text name = prefix;
            for (char c : text) {
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') {
                    name += c;
                } else if (!name.ends_with('_')) {
                    name += '_';
                }
            }

            while (name.ends_with('_')) {
                name.pop_back();
            }

            Text unique = name;
            for (u32 i = 2; !names.insert(unique).second; ++i) {
                unique = name + "_" + std::to_string(i);
            }

            return unique;
        }

        /** @brief Return the field table of a type. Copy it from another module, whose constants cannot be linked. */
        Text get_record(const Text& type) {
            if (const auto it = records.find(type); it != records.end()) {
                return it->second;
            }

            const Decl& d = resolver.types.at(type);
            if (d.order.empty()) {
                return records.emplace(type, "{}").first->second;
            }

            const Text               name = make_name("fields_", type);
            const Text               cpp  = "::" + to_cpp_name(d.space) + "::" + d.get_cooked_name();
            std::vector<Initializer> fields;
            for (const Member* m : d.order) {
                fields.push_back(make_instruction(m->shape, m->offset, name.substr(7) + "_" + m->name));
                fields.back().note = m->name + ": " + field_type(m->shape);
            }

            tables << indent(2) << "// Copy of a table of another module, which must match its type.\n"
                   << indent(2) << "static_assert(sizeof(" << cpp << ") == " << d.size << ");\n";
            for (const Member* m : d.order) {
                tables << indent(2) << "static_assert(offsetof(" << cpp << ", " << m->name << ") == " << m->offset
                       << ");\n";
            }

            tables << "\n";
            write_array(tables, "constexpr Field " + name, fields);
            return records.emplace(type, name).first->second;
        }

        /** @brief Create a loading instruction and write the tables of its children. */
        Initializer make_instruction(const Shape& s, u32 offset, const Text& path) {
            Text children;
            if (!s.args.empty()) {
                const Initializer element = make_instruction(s.args.front(), 0, path + "_element");
                children                  = make_name("element_", path);
                write_array(tables, "constexpr Field " + children, {element});
            } else if (s.kind == "Record" && get_record(s.target) != "{}") {
                children = get_record(s.target);
            }

            Initializer result;
            result.add("kind", "Kind::" + s.kind);
            result.add("offset", std::to_string(offset));
            result.add("size", std::to_string(s.size));
            result.add("alignment", std::to_string(s.alignment));
            if (s.count) {
                result.add("count", std::to_string(s.count));
            }

            if (!s.target.empty()) {
                result.add("target", "StringId::from_string(" + quote(s.target) + ")");
            }

            if (!children.empty()) {
                result.add("children", children);
            }

            return result;
        }

        /** @brief Write the description of an editable type once and return its name. */
        Text describe(const Shape& s, const std::map<Text, Decl>& declarations) {
            const Text type = field_type(s);
            if (described.contains(type)) {
                return described.at(type);
            }

            const u32 integer = get_integer_size(s.name);
            u32       count   = s.count;
            Text      kind, element, array, optional, asset, target;
            if (s.name == "bool") {
                kind = "Bool";
            } else if (integer) {
                kind = s.name.front() == 'i' ? "Signed" : "Unsigned";
            } else if (s.name == "f32" || s.name == "f64") {
                kind = "Float";
            } else if (s.name == "string") {
                kind = s.count ? "FixedString" : "String";
            } else if (s.name == "string_id") {
                kind = "StringId";
            } else if (s.name == "entity") {
                kind = "Entity";
            } else if (s.name == "object") {
                kind = "Object";
            } else if (s.name == "uuid") {
                kind = "Uuid";
            } else if (s.name == "ref") {
                kind  = "Asset";
                asset = s.target;
            } else if (s.name == "array" || s.name == "optional") {
                element = "&" + describe(s.args.front(), declarations);
                if (s.name == "optional") {
                    kind     = "Optional";
                    optional = "&optional_ops<" + s.source + ">";
                } else if (s.count) {
                    kind = "FixedArray";
                } else {
                    kind  = "Array";
                    array = "&array_ops<" + s.args.front().source + ">";
                }
            } else if (!s.target.empty()) {
                const auto& declaration = declarations.at(s.target);
                kind   = declaration.kind == "enum" ? "Enum" : declaration.kind == "flags" ? "Flags" : "Struct";
                target = "&description_of<" + s.source + ">";
            } else {
                const Shape number = get_math_number(s.name);
                kind               = "Math";
                count              = s.size / number.size;
                element            = "&" + describe(number, declarations);
            }

            Initializer value;
            value.add("kind", "ValueKind::" + kind);
            value.add("name", quote(type));
            value.add("size", "sizeof(" + s.source + ")");
            if (count) {
                value.add("count", std::to_string(count));
            }

            for (const auto& [name, text] :
                 {std::pair{"element", element}, std::pair{"array", array}, std::pair{"optional", optional}}) {
                if (!text.empty()) {
                    value.add(name, text);
                }
            }

            value.add_text("asset_type", asset);
            if (!target.empty()) {
                value.add("target", target);
            }

            const Text name = make_name("value_", type);
            metadata << indent(2) << "inline constexpr ValueDescription " << name << value.format_long(2) << ";\n\n";
            described.emplace(type, name);
            return name;
        }

        /** @brief Write the cooked or editable C++ type. */
        void emit_record(const Decl& d, bool editable) {
            auto&             out  = editable ? source : runtime;
            const auto        name = editable ? d.get_source_name() : d.get_cooked_name();
            std::vector<Line> lines;
            out << comment(d.docs, indent(1));
            if (d.is_enumeration()) {
                for (const auto& m : d.members) {
                    const Text value = m.value == "-9223372036854775808" ? "(-9223372036854775807LL - 1)" : m.value;
                    lines.push_back({m.docs, {}, m.name, " = " + value + (d.base == "u64" ? "ULL" : "")});
                }

                out << indent(1) << "enum class " << d.name << " : ::wmoge::" << d.base << " {\n";
                write_lines(out, lines, 2, ',');
                out << indent(1) << "};\n\n";
            } else if (editable) {
                for (const auto& m : d.members) {
                    lines.push_back({m.docs, m.shape.source, m.name, literal(m, true)});
                }

                out << indent(1) << "struct " << name << " {\n";
                write_lines(out, lines, 2, ';');
                out << indent(1) << "};\n\n";
            } else {
                out << indent(1) << "struct " << name << " {\n";
                if (d.kind == "component") {
                    out << indent(2) << "/// Full schema name, which identifies the component.\n"
                        << indent(2) << "static constexpr ::wmoge::StringView NAME = " << quote(d.get_full_name())
                        << ";\n"
                        << (d.order.empty() ? "" : "\n");
                }

                u32 end = 0;
                for (auto* m : d.order) {
                    lines.push_back({m->docs, m->shape.cooked, m->name, literal(*m, false)});
                    end = m->offset + m->shape.size;
                }

                if (end < d.size) {
                    lines.push_back({{}, "::wmoge::byte", "_padding[" + std::to_string(d.size - end) + "]", "{}"});
                }

                write_lines(out, lines, 2, ';');
                out << indent(1) << "};\n\n";
            }

            if (!editable) {
                out << indent(1) << "static_assert(sizeof(" << name << ") == " << d.size << ");\n"
                    << indent(1) << "static_assert(alignof(" << name << ") == " << d.alignment << ");\n"
                    << indent(1) << "static_assert(std::is_trivially_copyable_v<" << name << ">);\n";
                for (auto* m : d.order) {
                    out << indent(1) << "static_assert(offsetof(" << name << ", " << m->name << ") == " << m->offset
                        << ");\n";
                }

                out << "\n";
            }
        }

        /** @brief Write the settings table of a type and return its address, or empty text for other types. */
        Text emit_settings(const Decl& d, const std::map<Text, Decl>& declarations) {
            if (!d.attributes.contains("settings")) {
                return {};
            }

            std::vector<Initializer> fields;
            for (const auto& m : d.members) {
                const auto& s = m.shape;
                Text        values;
                Text        type = s.name;
                if (!s.target.empty()) {
                    const auto& enumeration = declarations.at(s.target);
                    type                    = enumeration.base;
                    values                  = make_name("values_", d.name + "_" + m.name);
                    std::vector<Initializer> items;
                    for (const auto& item : enumeration.members) {
                        items.emplace_back().add("name", quote(item.name));
                        items.back().add("value", quote(item.value));
                    }

                    write_array(tables, "constexpr EnumValue " + values, items);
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

                Initializer& field = fields.emplace_back();
                field.add("name", quote(m.name));
                field.add("type", quote(type));
                field.add("offset", std::to_string(m.offset));
                field.add_text("minimum", low);
                field.add_text("maximum", high);
                if (s.count) {
                    field.add("capacity", std::to_string(s.count));
                }

                for (const auto& [attribute, member] : {std::pair{"name", "caption"}, std::pair{"unit", "unit"}}) {
                    if (attrs.contains(attribute)) {
                        field.add(member, attrs.at(attribute)[0]);
                    }
                }

                field.add_flag("user", attrs.contains("user"));
                field.add_flag("live", attrs.contains("live"));
                if (!values.empty()) {
                    field.add("values", values);
                }
            }

            const Text options = d.members.empty() ? Text("{}") : make_name("options_", d.name);
            const Text name    = make_name("settings_", d.name);
            if (!d.members.empty()) {
                write_array(tables, "constexpr Setting " + options, fields);
            }

            Initializer table;
            table.add("section", d.attributes.at("settings")[0]);
            table.add("fields", options);
            table.add(
                "initialize",
                "[](void* storage) noexcept {\n" + indent(4) + "std::construct_at(static_cast<::"
                    + to_cpp_name(d.get_full_name()) + "*>(storage));\n" + indent(3) + "}"
            );
            tables << indent(2) << "constexpr SettingsTable " << name << table.format_long(2) << ";\n\n";
            return "&" + name;
        }

        /** @brief Write the description of a saved value once and return its name. */
        Text get_saved_value(const Shape& s) {
            const Text type = field_type(s);
            if (const auto it = saved.find(type); it != saved.end()) {
                return it->second;
            }

            Text kind, element, names_table, table, target;
            u32  count = s.count;
            if (s.name == "array" || s.name == "optional") {
                kind    = s.name == "optional" ? "Optional" : s.count ? "FixedArray" : "Array";
                element = "&" + get_saved_value(s.args.front());
            } else if (!s.target.empty() && s.name != "ref") {
                const Decl& d = resolver.types.at(s.target);
                kind          = d.kind == "enum" ? "Enum" : d.kind == "flags" ? "Flags" : "Struct";
                if (d.is_enumeration()) {
                    std::vector<Initializer> items;
                    for (const Member& m : d.members) {
                        items.emplace_back().add("name", "StringId::from_string(" + quote(m.name) + ")");
                        items.back().add("value", "static_cast<u64>(::" + to_cpp_name(s.target) + "::" + m.name + ")");
                    }

                    names_table = make_name("saved_names_", type);
                    write_array(tables, "constexpr SaveName " + names_table, items);
                } else {
                    table = "&" + emit_saved_fields(d, make_name("all_", type), true);
                }
            } else if (s.name == "ref") {
                kind   = "Asset";
                target = s.target;
            } else if (s.name == "string") {
                kind = "String";
            } else if (s.name == "string_id") {
                kind = "StringId";
            } else if (s.name == "object" || s.name == "uuid") {
                kind = "Uuid";
            } else if (s.name == "bool") {
                kind = "Bool";
            } else if (s.name == "f32" || s.name == "f64") {
                kind = "Float";
            } else if (get_integer_size(s.name)) {
                kind = s.name.front() == 'i' ? "Signed" : "Unsigned";
            } else {
                const Shape number = get_math_number(s.name);
                kind               = "Math";
                count              = s.size / number.size;
                element            = "&" + get_saved_value(number);
            }

            Initializer value;
            value.add("kind", "SaveKind::" + kind);
            value.add("size", std::to_string(s.size));
            value.add("alignment", std::to_string(s.alignment));
            if (count) {
                value.add("count", std::to_string(count));
            }

            if (!target.empty()) {
                value.add("target", "StringId::from_string(" + quote(target) + ")");
            }

            for (const auto& [name, text] :
                 {std::pair{"names", names_table}, std::pair{"element", element}, std::pair{"table", table}}) {
                if (!text.empty()) {
                    value.add(name, text);
                }
            }

            const Text name = make_name("saved_value_", type);
            tables << indent(2) << "constexpr SaveValue " << name << value.format_long(2) << ";\n\n";
            saved.emplace(type, name);
            return name;
        }

        /** @brief Write the table of all or only the marked fields of a struct and return its name. */
        Text emit_saved_fields(const Decl& d, const Text& suffix, bool is_complete) {
            std::vector<Initializer> fields;
            bool                     has_assets = false;
            bool                     has_arrays = false;
            for (const Member& m : d.members) {
                if (m.attributes.contains("editor_only") || (!is_complete && !m.attributes.contains("save"))) {
                    continue;
                }

                has_assets         = has_assets || m.shape.contains_asset_refs;
                has_arrays         = has_arrays || m.shape.dynamic;
                const Text   value = get_saved_value(m.shape);
                Initializer& field = fields.emplace_back();
                field.add("name", "StringId::from_string(" + quote(m.name) + ")");
                if (m.attributes.contains("was")) {
                    field.add("old_name", "StringId::from_string(" + m.attributes.at("was")[0] + ")");
                }

                field.add("offset", std::to_string(m.offset));
                field.add("value", "&" + value);
            }

            const Text  name = make_name("save_", suffix);
            Initializer table;
            if (!fields.empty()) {
                const Text items = make_name("saved_fields_", suffix);
                write_array(tables, "constexpr SaveField " + items, fields);
                table.add("fields", items);
            }

            table.add("size", std::to_string(d.size));
            table.add("alignment", std::to_string(d.alignment));
            table.add_flag("has_assets", has_assets);
            table.add_flag("has_arrays", has_arrays);
            table.add(
                "initialize",
                "[](void* storage) noexcept {\n" + indent(4) + "std::construct_at(static_cast<::" + to_cpp_name(d.space)
                    + "::" + d.get_cooked_name() + "*>(storage));\n" + indent(3) + "}"
            );
            tables << indent(2) << "constexpr SaveTable " << name << table.format_long(2) << ";\n\n";
            return name;
        }

        /** @brief Describe the members of a type. */
        std::vector<Initializer> describe_members(const Decl& d, const std::map<Text, Decl>& declarations) {
            std::vector<Initializer> result;
            for (const auto& m : d.members) {
                Shape shape = m.shape;
                if (d.is_enumeration()) {
                    shape.name   = d.base;
                    shape.source = "::wmoge::" + d.base;
                }

                Initializer member;
                member.add("name", quote(m.name));
                member.add("type", "&" + describe(shape, declarations));
                member.add_text("initial", m.value);
                member.add_text("attributes", attributes(m.attributes));
                member.add_text("documentation", m.docs);
                if (!d.is_enumeration()) {
                    member.add(
                        "offset",
                        "offsetof(::" + to_cpp_name(d.space) + "::" + d.get_source_name() + ", " + m.name + ")"
                    );
                }

                const auto it = std::find(d.order.begin(), d.order.end(), &m);
                if (it != d.order.end()) {
                    member.add("cooked_field", std::to_string(it - d.order.begin()));
                }

                member.add_flag("contains_asset_refs", shape.contains_asset_refs);
                member.add_flag("editor_only", m.attributes.contains("editor_only"));
                member.add_flag("on_demand", m.attributes.contains("on_demand"));
                result.push_back(std::move(member));
            }

            return result;
        }

        /** @brief Generate all three files of one schema. Types must follow those they contain. */
        void generate(const Declaration& context, const std::vector<const Decl*>& types) {
            const Text&    module           = context.module;
            const Text&    scope            = context.scope;
            const Text     include          = "<wmoge/" + module + "/" + context.stem + ".generated.hpp>";
            std::set<Text> runtime_includes = {
                "<wmoge/core/fixed_string.hpp>",
                "<wmoge/math/affine.hpp>",
                "<wmoge/math/color.hpp>",
                "<wmoge/math/transform.hpp>",
                "<wmoge/schema/schema.hpp>",
            };
            std::set<Text> source_includes = {include, "<wmoge/schema_tools/description.hpp>"};
            for (const auto& dependency : context.includes) {
                runtime_includes.insert("<wmoge/" + dependency + ".generated.hpp>");
                source_includes.insert("<wmoge/" + dependency + "_source.generated.hpp>");
            }

            if (!context.export_header.empty() && !types.empty()) {
                runtime_includes.insert("<" + context.export_header + ">");
            }

            runtime << "#pragma once\n\n";
            for (const auto& item : runtime_includes) {
                runtime << "#include " << item << "\n";
            }

            runtime << "\n#include <array>\n#include <cstddef>\n#include <type_traits>\n";
            source << "#pragma once\n\n#include <wmoge/core/config.hpp>\n\n#if WG_ENABLE_NON_RETAIL\n";
            for (const auto& item : source_includes) {
                source << indent(1) << "#include " << item << "\n";
            }

            source << "\n";
            for (const auto* item : {"cstddef", "optional", "string", "vector"}) {
                source << indent(1) << "#include <" << item << ">\n";
            }

            source << "\n";
            tables << "#include " << include << "\n";
            if (types.empty()) {
                source << "#endif // WG_ENABLE_NON_RETAIL\n";
                return;
            }

            const auto is_saved = [](const Member& m) { return m.attributes.contains("save"); };
            if (std::any_of(types.begin(), types.end(), [&](const Decl* d) {
                    return d->attributes.contains("settings") || std::ranges::any_of(d->members, is_saved);
                })) {
                tables << "\n#include <memory>\n";
            }

            // A schema file has one namespace.
            const Text space     = to_cpp_name(types.front()->space);
            const Text qualified = "::" + space + "::";
            const bool has_assets =
                std::any_of(types.begin(), types.end(), [](const Decl* d) { return d->kind == "asset"; });
            const bool has_sources =
                std::any_of(types.begin(), types.end(), [](const Decl* d) { return d->split || d->kind == "asset"; });
            for (const auto& [other_space, classes] : context.classes) {
                runtime << "\nnamespace " << to_cpp_name(other_space) << " {\n\n";
                for (const Text& name : classes) {
                    runtime << indent(1) << "class " << name << ";\n";
                }

                runtime << "\n} // namespace " << to_cpp_name(other_space) << "\n";
            }

            runtime << "\nnamespace " << space << " {\n\n";
            for (const auto* d : types) {
                if (d->kind == "asset") {
                    runtime << indent(1) << "class " << d->name << ";\n";
                }
            }

            runtime << (has_assets ? "\n" : "");
            if (has_sources) {
                source << "namespace " << space << " {\n\n";
            }

            tables << "\nnamespace wmoge::schema {\n\n" << indent(1) << "namespace " << scope << " {\n\n";
            std::ostringstream       externs;
            std::ostringstream       traits;
            std::ostringstream       accessors;
            std::ostringstream       definitions;
            std::ostringstream       declared_lookups;
            std::ostringstream       lookups;
            std::vector<Initializer> entries;
            std::vector<Initializer> descriptions;
            for (const auto* d : types) {
                const Text editable = qualified + d->get_source_name();
                const Text cooked   = qualified + d->get_cooked_name();
                const Text index    = std::to_string(entries.size());
                emit_record(*d, false);
                if (d->split) {
                    emit_record(*d, true);
                } else if (d->kind == "asset") {
                    source << indent(1) << "using " << d->get_source_name() << " = " << d->get_cooked_name() << ";\n\n";
                }

                if (d->kind == "asset") {
                    traits << indent(1) << "template<>\n"
                           << indent(1) << "struct AssetTraits<" << qualified << d->name << "> {\n"
                           << indent(2) << "using Desc = " << cooked << ";\n\n"
                           << indent(2) << "static constexpr StringId TYPE = StringId::from_string("
                           << quote(d->get_full_name()) << ");\n"
                           << indent(1) << "};\n\n";
                }

                const Text               record = d->order.empty() ? "{}" : "fields_" + d->name;
                std::vector<Initializer> fields;
                for (auto* m : d->order) {
                    fields.push_back(make_instruction(m->shape, m->offset, d->name + "_" + m->name));
                    fields.back().note = m->name + ": " + field_type(m->shape);
                }

                if (!fields.empty()) {
                    externs << indent(2) << "extern const Field " << record << "[" << fields.size() << "];\n";
                    write_array(tables, "extern constexpr Field " + record, fields);
                }

                records.emplace(d->get_full_name(), record);
                const Text   settings = emit_settings(*d, resolver.types);
                Initializer& entry    = entries.emplace_back();
                entry.add("id", "StringId::from_string(" + quote(d->get_full_name()) + ")");
                entry.add("layout", to_hex(d->hash));
                entry.add("size", std::to_string(d->size));
                entry.add("alignment", std::to_string(d->alignment));
                if (!fields.empty()) {
                    entry.add("fields", record);
                }

                if (!settings.empty()) {
                    entry.add("settings", settings);
                }

                if (std::ranges::any_of(d->members, is_saved)) {
                    entry.add("save", "&" + emit_saved_fields(*d, d->name, false));
                }

                accessors << indent(1) << "template<>\n"
                          << indent(1) << context.export_macro << " const Type& type_of<" << cooked
                          << ">() noexcept;\n\n";
                definitions << indent(1) << "template<>\n"
                            << indent(1) << "const Type& type_of<" << cooked << ">() noexcept {\n"
                            << indent(2) << "return " << scope << "::types[" << index << "];\n"
                            << indent(1) << "}\n\n";

                Initializer& description = descriptions.emplace_back();
                description.add("name", quote(d->get_full_name()));
                description.add("kind", quote(d->kind));
                description.add_text("attributes", attributes(d->attributes));
                description.add_text("documentation", d->docs);
                if (!d->members.empty()) {
                    const auto items   = describe_members(*d, resolver.types);
                    const Text members = make_name("members_", d->name);
                    write_array(metadata, "inline constexpr MemberDescription " + members, items);
                    description.add("members", members);
                }

                description.add_flag("contains_asset_refs", d->contains_asset_refs);
                if (!d->is_enumeration()) {
                    description.add("object", "&object_ops<" + editable + ">");
                }

                description.add("cooked", "&schema::type_of<" + cooked + ">");
                declared_lookups << indent(1) << "template<>\n"
                                 << indent(1) << "inline const Description& description_of<" << editable
                                 << ">() noexcept;\n\n";
                lookups << indent(1) << "template<>\n"
                        << indent(1) << "inline const Description& description_of<" << editable << ">() noexcept {\n"
                        << indent(2) << "return " << scope << "::descriptions[" << index << "];\n"
                        << indent(1) << "}\n\n";
            }

            runtime << "} // namespace " << space << "\n\nnamespace wmoge::schema {\n\n"
                    << indent(1) << "namespace " << scope << " {\n\n"
                    << externs.str() << indent(2)
                    << (externs.str().empty() ? "extern const Type types[" : "extern const Type  types[")
                    << types.size() << "];\n\n"
                    << indent(1) << "} // namespace " << scope << "\n\n"
                    << accessors.str() << traits.str() << indent(1) << "[[nodiscard]] " << context.export_macro
                    << " Status register_" << module
                    << "(TypeRegistry& registry) noexcept;\n\n} // namespace wmoge::schema\n";

            write_array(tables, "extern constexpr Type types", entries);
            tables << indent(1) << "} // namespace " << scope << "\n\n"
                   << definitions.str() << "} // namespace wmoge::schema\n";

            write_array(metadata, "inline constexpr Description descriptions", descriptions);
            if (has_sources) {
                source << "} // namespace " << space << "\n\n";
            }

            source << "namespace wmoge::schema_tools {\n\n"
                   << declared_lookups.str() << indent(1) << "namespace " << scope << " {\n\n"
                   << metadata.str() << indent(1) << "} // namespace " << scope << "\n\n"
                   << lookups.str() << "} // namespace wmoge::schema_tools\n\n#endif // WG_ENABLE_NON_RETAIL\n";
        }
    };

} // namespace wmoge::schema_tools::detail
