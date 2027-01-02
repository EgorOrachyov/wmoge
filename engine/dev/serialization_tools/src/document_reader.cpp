// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization_tools/document.hpp>

#include "scalar_internal.hpp"

#include <wmoge/reflection/attributes.hpp>
#include <wmoge/serialization_tools/validation.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <map>
#include <set>

namespace wmoge::serialization_tools {

    using namespace reflection;

    namespace {

        [[nodiscard]] bool is_null(const yaml::Node& node) {
            return node.kind == yaml::Kind::Scalar && !node.quoted
                   && (node.value.empty() || node.value == "~" || node.value == "null");
        }

        [[nodiscard]] std::string quote(StringView text) {
            return "'" + std::string(text) + "'";
        }

        /** @brief Check a type name from a file against the current and the previous name. */
        [[nodiscard]] bool matches_type(const Description& type, StringView name) {
            if (type.name == name) {
                return true;
            }

            const StringView space = type.name.substr(0, type.name.rfind('.') + 1);
            for (const Attribute& attribute : parse_attributes(type.attributes)) {
                if (attribute.name == "was" && std::string(space) + unquote(attribute.args.front()) == name) {
                    return true;
                }
            }

            return false;
        }

        /** @brief Fills an object with defaults from a parsed file and remembers the line of each field. */
        class DocumentReader {
        public:
            explicit DocumentReader(Diagnostics& diagnostics)
                : m_diagnostics(&diagnostics) {}

            /** @brief Change only the fields of the node. An array is replaced as a whole. */
            void merge(const yaml::Node& node, ObjectView object) {
                m_lines[{}] = node.line;
                read_object(node, object);
                if (m_failed.empty()) {
                    Diagnostics found;
                    validate(object, found);
                    for (Diagnostic& item : found.items) {
                        const u32 line = find_line(item.path);
                        m_diagnostics->add(line, std::move(item.path), std::move(item.message));
                    }
                }
            }

            void read(const yaml::Node& node, ObjectView object) {
                m_lines[{}] = node.line;
                read_object(node, object);

                Diagnostics found;
                validate(object, found);
                for (Diagnostic& item : found.items) {
                    m_rejected.insert(item.path);
                    if (!has_failed(item.path)) {
                        const u32 line = find_line(item.path);
                        m_diagnostics->add(line, std::move(item.path), std::move(item.message));
                    }
                }

                // Read again without the rejected values, so they keep their defaults. All problems are known by now.
                if (!m_rejected.empty()) {
                    Diagnostics ignored;
                    m_diagnostics = &ignored;
                    object.reset();
                    read_object(node, object);
                }
            }

        private:
            void read_object(const yaml::Node& node, ObjectView object) {
                if (is_null(node)) {
                    return;
                }

                if (node.kind != yaml::Kind::Map) {
                    fail(node, "expected the fields of " + std::string(object.type().name));
                    return;
                }

                std::set<const MemberDescription*> seen;
                for (const yaml::Node& child : node.children) {
                    const MemberDescription* const member = find_member(object.type(), child.key);
                    const usize                    length = push(member ? member->name : StringView(child.key), child);
                    if (!member) {
                        fail(child, "unknown field of " + std::string(object.type().name));
                    } else if (!seen.insert(member).second) {
                        fail(child, "the field is set twice by its current and previous name");
                    } else {
                        read_value(child, object.field(*member));
                    }

                    m_path.resize(length);
                }
            }

            void read_value(const yaml::Node& node, ValueView value) {
                if (m_rejected.contains(m_path)) {
                    return;
                }

                switch (value.kind()) {
                    case ValueKind::Struct:
                        read_object(node, value.object());
                        return;
                    case ValueKind::Optional:
                        if (is_null(node)) {
                            value.reset();
                        } else {
                            read_value(node, value.emplace());
                        }

                        return;
                    case ValueKind::Array:
                    case ValueKind::FixedArray:
                        read_array(node, value);
                        return;
                    case ValueKind::Math:
                        read_math(node, value);
                        return;
                    case ValueKind::Flags:
                        read_flags(node, value);
                        return;
                    default:
                        break;
                }

                if (node.kind != yaml::Kind::Scalar) {
                    fail(node, "expected a single value of type " + std::string(value.type().name));
                } else if (!read_scalar(node, value)) {
                    fail(node, quote(node.value) + " is not a valid " + std::string(value.type().name));
                }
            }

            [[nodiscard]] bool read_scalar(const yaml::Node& node, ValueView value) {
                switch (value.kind()) {
                    case ValueKind::Bool:
                        if (node.quoted || (node.value != "true" && node.value != "false")) {
                            return false;
                        }

                        value.set_bool(node.value == "true");
                        return true;
                    case ValueKind::Signed:
                    case ValueKind::Unsigned: {
                        u64 number = 0;
                        if (node.quoted || !parse_integer(node.value, value.type(), number)) {
                            return false;
                        }

                        value.set_integer(number);
                        return true;
                    }
                    case ValueKind::Float: {
                        f64 number = 0;
                        if (node.quoted || !parse_float(node.value, value.type(), number)) {
                            return false;
                        }

                        value.set_float(number);
                        return true;
                    }
                    case ValueKind::Enum:
                        for (const MemberDescription& member : value.type().target().members) {
                            if (member.name == node.value) {
                                value.set_integer(get_member_value(member));
                                return true;
                            }
                        }

                        return false;
                    case ValueKind::Asset:
                    case ValueKind::Entity:
                    case ValueKind::Object:
                    case ValueKind::Uuid: {
                        Uuid       id;
                        const bool is_node = value.kind() == ValueKind::Entity && !node.quoted;
                        if (!is_null(node) && !(is_node && parse_node_id(node.value, id))
                            && !parse_uuid(node.value, id)) {
                            return false;
                        }

                        value.set_id(id);
                        return true;
                    }
                    case ValueKind::String:
                    case ValueKind::StringId:
                    case ValueKind::FixedString:
                        return !is_null(node) && value.set_text(node.value);
                    default:
                        return false;
                }
            }

            void read_array(const yaml::Node& node, ValueView value) {
                if (node.kind != yaml::Kind::List) {
                    fail(node, "expected a list");
                    return;
                }

                const usize count = node.children.size();
                if (value.kind() == ValueKind::Array) {
                    value.resize(0);
                    value.resize(count);
                } else if (count > value.size()) {
                    // Missing elements keep their default, such as unused materials.
                    fail(node, "expected at most " + std::to_string(value.size()) + " elements");
                    return;
                }

                for (usize i = 0; i < count; ++i) {
                    const usize length = push('[' + std::to_string(i) + ']', node.children[i], false);
                    read_value(node.children[i], value.element(i));
                    m_path.resize(length);
                }
            }

            /** @brief Read the numbers of a math type in storage order, and a transform by its parts. */
            void read_math(const yaml::Node& node, ValueView value) {
                if (value.type().name != "Transform") {
                    read_numbers(node, value, 0, value.size());
                    return;
                }

                if (node.kind != yaml::Kind::Map) {
                    fail(node, "expected translation, rotation and scale");
                    return;
                }

                for (const yaml::Node& child : node.children) {
                    const usize length = push(child.key, child);
                    if (child.key == "translation") {
                        read_numbers(child, value, 0, 3);
                    } else if (child.key == "rotation") {
                        read_numbers(child, value, 3, 4);
                    } else if (child.key == "scale") {
                        read_numbers(child, value, 7, 3);
                    } else {
                        fail(child, "unknown field of Transform");
                    }

                    m_path.resize(length);
                }
            }

            void read_numbers(const yaml::Node& node, ValueView value, usize first, usize count) {
                if (node.kind != yaml::Kind::List || node.children.size() != count) {
                    fail(node, "expected a list of " + std::to_string(count) + " numbers");
                    return;
                }

                for (usize i = 0; i < count; ++i) {
                    const usize length = push('[' + std::to_string(i) + ']', node.children[i], false);
                    read_value(node.children[i], value.element(first + i));
                    m_path.resize(length);
                }
            }

            void read_flags(const yaml::Node& node, ValueView value) {
                if (node.kind != yaml::Kind::List) {
                    fail(node, "expected a list of names from " + std::string(value.type().name));
                    return;
                }

                u64 bits = 0;
                for (const yaml::Node& child : node.children) {
                    const auto members = value.type().target().members;
                    auto       it      = members.begin();
                    while (it != members.end() && it->name != child.value) {
                        ++it;
                    }

                    if (it == members.end()) {
                        fail(child, quote(child.value) + " is not a valid " + std::string(value.type().name));
                        return;
                    }

                    bits |= get_member_value(*it);
                }

                value.set_integer(bits);
            }

            /** @brief Append to the current path, store its line and return the previous length. */
            usize push(StringView name, const yaml::Node& node, bool separate = true) {
                const usize length = m_path.size();
                if (length && separate) {
                    m_path += '.';
                }

                m_path += name;
                m_lines.emplace(m_path, node.line);
                return length;
            }

            void fail(const yaml::Node& node, std::string message) {
                m_failed.insert(m_path);
                m_diagnostics->add(node.line, m_path, std::move(message));
            }

            /** @brief Cut the last element of a path. Return false if it has only one. */
            [[nodiscard]] static bool pop(std::string& path) {
                const usize end = path.find_last_of(".[");
                path.resize(end == std::string::npos ? 0 : end);
                return !path.empty();
            }

            /** @brief Check whether a value or one that contains it was reported already. */
            [[nodiscard]] bool has_failed(std::string path) const {
                do {
                    if (m_failed.contains(path)) {
                        return true;
                    }
                } while (pop(path));

                return m_failed.contains(path);
            }

            /** @brief Return the line of a field, or of the closest one that contains it. */
            [[nodiscard]] u32 find_line(std::string path) const {
                while (!m_lines.contains(path)) {
                    static_cast<void>(pop(path));
                }

                return m_lines.at(path);
            }

        private:
            Diagnostics*               m_diagnostics;
            std::string                m_path;
            std::map<std::string, u32> m_lines;
            std::set<std::string>      m_failed;
            std::set<std::string>      m_rejected; ///< Values that violate their type or attributes.
        };

    } // namespace

    Document::Document() noexcept = default;
    Document::~Document()         = default;

    bool Document::parse(const std::string& file, const std::string& text, Diagnostics& diagnostics) {
        m_root = std::make_unique<yaml::Node>();
        m_type.clear();
        m_id = {};
        m_import.reset();
        diagnostics.file = file;

        const usize count = diagnostics.items.size();
        if (yaml::Error error = yaml::parse(file, text, *m_root); !error.message.empty()) {
            diagnostics.add(error.line, {}, std::move(error.message));
            m_root.reset();
            return false;
        }

        for (const yaml::Node& node : m_root->children) {
            if (node.key == "type") {
                m_type = node.value;
            } else if (node.key == "id") {
                if (!parse_uuid(node.value, m_id) || !m_id) {
                    diagnostics.add(node.line, "id", quote(node.value) + " is not a valid UUID");
                }
            } else if (node.key == "version") {
                if (node.value != std::to_string(DOCUMENT_VERSION)) {
                    diagnostics.add(node.line, "version", "unsupported version " + quote(node.value));
                }
            } else if (node.key == "import") {
                parse_import(node, diagnostics);
            } else if (node.key != "data") {
                diagnostics.add(node.line, node.key, "unknown section");
            }
        }

        if (m_type.empty()) {
            diagnostics.add(m_root->line, "type", "a value is required");
        }

        if (!m_root->find("version")) {
            diagnostics.add(m_root->line, "version", "a value is required");
        }

        return diagnostics.items.size() == count;
    }

    void Document::parse_import(const yaml::Node& node, Diagnostics& diagnostics) {
        m_import.emplace();
        for (const yaml::Node& child : node.children) {
            std::string* const value = child.key == "importer" ? &m_import->importer
                                       : child.key == "source" ? &m_import->source
                                       : child.key == "part"   ? &m_import->part
                                                               : nullptr;
            if (value && child.kind == yaml::Kind::Scalar) {
                *value = child.value;
            } else if (value) {
                diagnostics.add(child.line, "import." + child.key, "expected a text");
            } else if (child.key != "settings") {
                diagnostics.add(child.line, "import." + child.key, "unknown field");
            }
        }

        if (m_import->importer.empty()) {
            diagnostics.add(node.line, "import.importer", "a value is required");
        }

        if (m_import->source.empty()) {
            diagnostics.add(node.line, "import.source", "a value is required");
        }
    }

    bool Document::has_data() const noexcept {
        return data() != nullptr;
    }

    bool Document::read_import_settings(ObjectView settings, Diagnostics& diagnostics) const {
        const yaml::Node* const section = m_root ? m_root->find("import") : nullptr;
        const yaml::Node* const node    = section ? section->find("settings") : nullptr;
        if (!node) {
            settings.reset();
            return section != nullptr;
        }

        return read_fields(*node, "import.settings", settings, ReadMode::Replace, diagnostics);
    }

    const yaml::Node* Document::data() const noexcept {
        return m_root ? m_root->find("data") : nullptr;
    }

    bool read_fields(
        const yaml::Node&  node,
        const std::string& path,
        ObjectView         object,
        ReadMode           mode,
        Diagnostics&       diagnostics
    ) {
        Diagnostics    found;
        DocumentReader reader(found);
        if (mode == ReadMode::Replace) {
            object.reset();
            reader.read(node, object);
        } else {
            reader.merge(node, object);
        }

        for (Diagnostic& item : found.items) {
            const char* const separator = path.empty() || item.path.empty() || item.path.front() == '[' ? "" : ".";
            diagnostics.add(item.line, path + separator + item.path, std::move(item.message));
        }

        return found.empty();
    }

    bool
    read_plain_document(const std::string& file, const std::string& text, ObjectView object, Diagnostics& diagnostics) {
        object.reset();
        diagnostics.file = file;
        yaml::Node root;
        if (yaml::Error error = yaml::parse(file, text, root); !error.message.empty()) {
            diagnostics.add(error.line, {}, std::move(error.message));
            return false;
        }

        const usize count = diagnostics.items.size();
        DocumentReader(diagnostics).read(root, object);
        return diagnostics.items.size() == count;
    }

    bool Document::read(ObjectView object, Diagnostics& diagnostics) const {
        object.reset();
        if (!m_root) {
            return false;
        }

        const usize        count = diagnostics.items.size();
        const Description& type  = object.type();
        if (!matches_type(type, m_type)) {
            diagnostics
                .add(m_root->line, "type", "expected " + std::string(type.name) + " instead of " + quote(m_type));
            return false;
        }

        if ((type.kind == "asset") != !m_id.is_null()) {
            diagnostics.add(m_root->line, "id", m_id ? "only assets have an ID" : "an asset needs an ID");
        }

        const yaml::Node        empty{.line = m_root->line};
        const yaml::Node* const data = m_root->find("data");
        DocumentReader(diagnostics).read(data ? *data : empty, object);
        return diagnostics.items.size() == count;
    }

} // namespace wmoge::serialization_tools
