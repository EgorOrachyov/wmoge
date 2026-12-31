// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/document.hpp>

#include "scalar_internal.hpp"

#include <wmoge/serialization_tools/node_id.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <vector>

namespace wmoge::serialization_tools {

    using namespace reflection;

    namespace {

        enum class OutputKind : u8 {
            Literal, ///< Number, boolean or null, written as it is.
            Plain,   ///< Text that YAML always reads as text.
            Text,    ///< Text that may need quotes.
            List,
            Map,
        };

        /** @brief Value of the file to write. */
        struct OutputNode {
            OutputKind              kind = OutputKind::Literal;
            std::string             key; ///< Empty except for members of a map.
            std::string             value;
            std::vector<OutputNode> children;

            [[nodiscard]] bool is_scalar() const { return kind != OutputKind::List && kind != OutputKind::Map; }
        };

        /** @brief Converts an object to nodes without its default values. */
        class DocumentWriter {
        public:
            explicit DocumentWriter(Diagnostics& diagnostics)
                : m_diagnostics(&diagnostics) {}

            void convert(ObjectView object, OutputNode& out_node) {
                const OwnedObject defaults(object.type());
                convert(object, defaults.view(), out_node);
            }

        private:
            void convert(ObjectView object, ObjectView defaults, OutputNode& out_node) {
                out_node.kind = OutputKind::Map;
                for (const MemberDescription& member : object.type().members) {
                    const ValueView value   = object.field(member);
                    const ValueView initial = defaults.field(member);
                    if (is_equal(value, initial)) {
                        continue;
                    }

                    const usize length = m_path.size();
                    if (length) {
                        m_path += '.';
                    }

                    m_path += member.name;
                    OutputNode& child = out_node.children.emplace_back();
                    child.key         = member.name;
                    convert(value, child);
                    m_path.resize(length);
                }
            }

            void convert(ValueView value, OutputNode& out_node) {
                switch (value.kind()) {
                    case ValueKind::Bool:
                        out_node.value = value.get_bool() ? "true" : "false";
                        break;
                    case ValueKind::Signed:
                    case ValueKind::Unsigned:
                        out_node.value = format_integer(value.get_integer(), value.type());
                        break;
                    case ValueKind::Float:
                        if (!std::isfinite(value.get_float())) {
                            fail("expected a finite number");
                        }

                        out_node.value = format_float(value.get_float(), value.type());
                        break;
                    case ValueKind::Math:
                        convert_math(value, out_node);
                        break;
                    case ValueKind::String:
                    case ValueKind::StringId:
                    case ValueKind::FixedString:
                        if (!is_utf8(value.get_text())) {
                            fail("expected UTF-8 text");
                        }

                        out_node.kind  = OutputKind::Text;
                        out_node.value = value.get_text();
                        break;
                    case ValueKind::Enum:
                    case ValueKind::Flags:
                        convert_names(value, out_node);
                        break;
                    case ValueKind::Struct:
                        convert(value.object(), out_node);
                        break;
                    case ValueKind::Asset:
                    case ValueKind::Entity:
                    case ValueKind::Object:
                        convert_id(value, out_node);
                        break;
                    case ValueKind::Array:
                    case ValueKind::FixedArray:
                        convert_elements(value, 0, value.size(), out_node);
                        break;
                    case ValueKind::Optional:
                        convert_optional(value, out_node);
                        break;
                }
            }

            void convert_id(ValueView value, OutputNode& out_node) {
                const Uuid id   = value.get_id();
                const u64  node = value.kind() == ValueKind::Entity ? get_node_id(id) : 0;
                if (!id || node) {
                    out_node.value = node ? std::to_string(node) : "null";
                    return;
                }

                out_node.kind  = OutputKind::Plain;
                out_node.value = format_uuid(id);
            }

            void convert_elements(ValueView value, usize first, usize count, OutputNode& out_node) {
                out_node.kind      = OutputKind::List;
                const usize length = m_path.size();
                for (usize i = first; i < first + count; ++i) {
                    m_path += '[' + std::to_string(i) + ']';
                    convert(value.element(i), out_node.children.emplace_back());
                    m_path.resize(length);
                }
            }

            void convert_math(ValueView value, OutputNode& out_node) {
                if (value.type().name != "Transform") {
                    convert_elements(value, 0, value.size(), out_node);
                    return;
                }

                out_node.kind       = OutputKind::Map;
                const auto add_part = [&](const char* name, usize first, usize count) {
                    OutputNode& part = out_node.children.emplace_back();
                    part.key         = name;
                    convert_elements(value, first, count, part);
                };
                add_part("translation", 0, 3);
                add_part("rotation", 3, 4);
                add_part("scale", 7, 3);
            }

            void convert_names(ValueView value, OutputNode& out_node) {
                const u64 number = value.get_integer();
                u64       known  = 0;
                for (const MemberDescription& member : value.type().target().members) {
                    const u64 bits = get_member_value(member);
                    if (value.kind() == ValueKind::Enum && bits == number) {
                        out_node.kind  = OutputKind::Text;
                        out_node.value = member.name;
                        return;
                    }

                    if (value.kind() == ValueKind::Flags && (number & bits)) {
                        known |= bits;
                        OutputNode& child = out_node.children.emplace_back();
                        child.kind        = OutputKind::Text;
                        child.value       = member.name;
                    }
                }

                out_node.kind = OutputKind::List;
                if (value.kind() == ValueKind::Enum || known != number) {
                    fail("unknown value of " + std::string(value.type().name));
                }
            }

            void convert_optional(ValueView value, OutputNode& out_node) {
                if (!value.has_value()) {
                    out_node.value = "null";
                    return;
                }

                const ValueView present = value.value();
                convert(present, out_node);
                if (out_node.kind != OutputKind::Literal || out_node.value != "null") {
                    return;
                }

                // Null already means that the outer value is absent.
                if (present.kind() == ValueKind::Optional) {
                    fail("an optional value that contains an absent one has no text form");
                } else {
                    out_node.kind  = OutputKind::Plain;
                    out_node.value = format_uuid({});
                }
            }

            void fail(std::string message) { m_diagnostics->add(0, m_path, std::move(message)); }

        private:
            Diagnostics* m_diagnostics;
            std::string  m_path;
        };

        /** @brief Return whether YAML and JSON both read a text without quotes as a number, boolean or null. */
        [[nodiscard]] bool is_literal(const std::string& text) {
            if (text == "true" || text == "false" || text == "null") {
                return true;
            }

            f64        number = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
            return result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(number);
        }

        [[nodiscard]] OutputNode to_output(const yaml::Node& node) {
            OutputNode result;
            result.key   = node.key;
            result.value = node.value;
            for (const yaml::Node& child : node.children) {
                result.children.push_back(to_output(child));
            }

            Uuid id;
            if (node.kind != yaml::Kind::Scalar) {
                result.kind = node.kind == yaml::Kind::Map ? OutputKind::Map : OutputKind::List;
            } else if (node.quoted) {
                result.kind = OutputKind::Text;
            } else if (node.value.empty() || node.value == "~") {
                result.value = "null";
            } else if (!is_literal(node.value)) {
                result.kind = parse_uuid(node.value, id) ? OutputKind::Plain : OutputKind::Text;
            }

            return result;
        }

        [[nodiscard]] yaml::Node to_node(const OutputNode& node) {
            yaml::Node result;
            result.key    = node.key;
            result.value  = node.value;
            result.quoted = node.kind == OutputKind::Text;
            result.kind   = node.kind == OutputKind::Map    ? yaml::Kind::Map
                            : node.kind == OutputKind::List ? yaml::Kind::List
                                                            : yaml::Kind::Scalar;
            for (const OutputNode& child : node.children) {
                result.children.push_back(to_node(child));
            }

            return result;
        }

        void append_quoted(const std::string& text, std::string& out_text) {
            constexpr char DIGITS[] = "0123456789abcdef";
            out_text += '"';
            for (const char c : text) {
                if (c == '"' || c == '\\') {
                    out_text += '\\';
                    out_text += c;
                } else if (c == '\n') {
                    out_text += "\\n";
                } else if (c == '\r') {
                    out_text += "\\r";
                } else if (c == '\t') {
                    out_text += "\\t";
                } else if (static_cast<u8>(c) < 0x20 || c == 0x7f) {
                    out_text += "\\u00";
                    out_text += DIGITS[static_cast<u8>(c) >> 4];
                    out_text += DIGITS[static_cast<u8>(c) & 15];
                } else {
                    out_text += c;
                }
            }

            out_text += '"';
        }

        /** @brief Check for text that no YAML parser reads as something else. */
        [[nodiscard]] bool is_plain_text(const std::string& text) {
            if (text.empty() || !(std::isalpha(static_cast<u8>(text.front())) || text.front() == '_')
                || !std::all_of(text.begin(), text.end(), [](char c) {
                       return static_cast<u8>(c) < 0x80
                              && (std::isalnum(static_cast<u8>(c)) || c == '_' || c == '-' || c == '.' || c == '/');
                   })) {
                return false;
            }

            std::string lower = text;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
                return static_cast<char>(std::tolower(static_cast<u8>(c)));
            });
            constexpr StringView RESERVED[] = {"true", "false", "null", "yes", "no", "on", "off", "y", "n"};
            return std::find(std::begin(RESERVED), std::end(RESERVED), lower) == std::end(RESERVED);
        }

        void append_yaml_scalar(const OutputNode& node, std::string& out_text) {
            if (node.kind == OutputKind::Text && !is_plain_text(node.value)) {
                append_quoted(node.value, out_text);
            } else {
                out_text += node.value;
            }
        }

        /** @brief Write a value within one line. */
        void append_yaml_inline(const OutputNode& node, std::string& out_text) {
            if (node.is_scalar()) {
                append_yaml_scalar(node, out_text);
                return;
            }

            const bool is_map = node.kind == OutputKind::Map;
            out_text += is_map ? '{' : '[';
            for (const OutputNode& child : node.children) {
                out_text += &child == node.children.data() ? "" : ", ";
                if (is_map) {
                    out_text += child.key + ": ";
                }

                append_yaml_inline(child, out_text);
            }

            out_text += is_map ? '}' : ']';
        }

        [[nodiscard]] bool is_yaml_inline(const OutputNode& node) {
            return node.children.empty()
                   || (node.kind == OutputKind::List
                       && std::all_of(node.children.begin(), node.children.end(), [](const OutputNode& child) {
                              return child.kind == OutputKind::Literal;
                          }));
        }

        /** @brief Write the members of a map. The caller has already indented the first one. */
        void append_yaml_map(const OutputNode& node, usize indent, std::string& out_text) {
            for (const OutputNode& child : node.children) {
                if (&child != node.children.data()) {
                    out_text.append(indent, ' ');
                }

                out_text += child.key + ":";
                if (is_yaml_inline(child)) {
                    out_text += ' ';
                    append_yaml_inline(child, out_text);
                    out_text += '\n';
                    continue;
                }

                out_text += '\n';
                if (child.kind == OutputKind::Map) {
                    out_text.append(indent + 2, ' ');
                    append_yaml_map(child, indent + 2, out_text);
                    continue;
                }

                for (const OutputNode& element : child.children) {
                    out_text.append(indent + 2, ' ');
                    out_text += "- ";
                    if (element.kind == OutputKind::Map && !element.children.empty()) {
                        append_yaml_map(element, indent + 4, out_text);
                    } else {
                        append_yaml_inline(element, out_text);
                        out_text += '\n';
                    }
                }
            }
        }

        void append_json(const OutputNode& node, usize indent, std::string& out_text) {
            if (node.kind == OutputKind::Literal) {
                out_text += node.value;
                return;
            }

            if (node.is_scalar()) {
                append_quoted(node.value, out_text);
                return;
            }

            const bool is_map    = node.kind == OutputKind::Map;
            const bool is_inline = is_yaml_inline(node);
            out_text += is_map ? '{' : '[';
            for (const OutputNode& child : node.children) {
                out_text += &child == node.children.data() ? "" : is_inline ? ", " : ",";
                if (!is_inline) {
                    out_text += '\n';
                    out_text.append(indent + 2, ' ');
                }

                if (is_map) {
                    out_text += '"' + child.key + "\": ";
                }

                append_json(child, indent + 2, out_text);
            }

            if (!is_inline) {
                out_text += '\n';
                out_text.append(indent, ' ');
            }

            out_text += is_map ? '}' : ']';
        }

    } // namespace

    bool write_document(
        ObjectView   object,
        const Uuid&  id,
        TextFormat   format,
        std::string& out_text,
        Diagnostics& diagnostics
    ) {
        if ((object.type().kind == "asset") != !id.is_null()) {
            out_text.clear();
            diagnostics.add(0, "id", id ? "only assets have an ID" : "an asset needs an ID");
            return false;
        }

        return write_document({.type = object.type().name, .id = id, .data = &object}, format, out_text, diagnostics);
    }

    bool
    write_document(const DocumentContent& content, TextFormat format, std::string& out_text, Diagnostics& diagnostics) {
        out_text.clear();
        const usize count = diagnostics.items.size();
        OutputNode  root;
        root.kind = OutputKind::Map;
        root.children.push_back({OutputKind::Text, "type", std::string(content.type), {}});
        if (content.id) {
            root.children.push_back({OutputKind::Plain, "id", format_uuid(content.id), {}});
        }

        root.children.push_back({OutputKind::Literal, "version", std::to_string(DOCUMENT_VERSION), {}});
        if (content.import) {
            OutputNode section{OutputKind::Map, "import", {}, {}};
            section.children.push_back({OutputKind::Text, "importer", content.import->importer, {}});
            section.children.push_back({OutputKind::Text, "source", content.import->source, {}});
            if (!content.import->part.empty()) {
                section.children.push_back({OutputKind::Text, "part", content.import->part, {}});
            }

            if (content.settings) {
                OutputNode settings;
                settings.key = "settings";
                DocumentWriter(diagnostics).convert(*content.settings, settings);
                if (!settings.children.empty()) {
                    section.children.push_back(std::move(settings));
                }
            }

            root.children.push_back(std::move(section));
        }

        if (content.data_node) {
            root.children.push_back(to_output(*content.data_node));
            root.children.back().key = "data";
        } else if (content.data) {
            OutputNode& data = root.children.emplace_back();
            data.key         = "data";
            DocumentWriter(diagnostics).convert(*content.data, data);
        }

        if (diagnostics.items.size() != count) {
            return false;
        }

        if (format == TextFormat::Yaml) {
            append_yaml_map(root, 0, out_text);
        } else {
            append_json(root, 0, out_text);
            out_text += '\n';
        }

        return true;
    }

    bool write_fields(ObjectView object, yaml::Node& out_node, Diagnostics& diagnostics) {
        const usize count = diagnostics.items.size();
        OutputNode  output;
        DocumentWriter(diagnostics).convert(object, output);
        out_node = to_node(output);
        return diagnostics.items.size() == count;
    }

} // namespace wmoge::serialization_tools
