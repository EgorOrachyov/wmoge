// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/scene_tools/scene_document.hpp>

#include <wmoge/math/quat.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/node_id.hpp>
#include <wmoge/world/light_group_names.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <cmath>
#include <map>
#include <set>

namespace wmoge::scene_tools {

    using namespace reflection;
    using namespace serialization_tools;

    namespace {

        [[nodiscard]] bool is_written_by_compiler(StringView component) noexcept {
            return component == "wmoge.world.Transform" || component == "wmoge.world.Parent"
                   || component == "wmoge.world.PersistentObject" || component == "wmoge.world.Static";
        }

        /** @brief Reads the sections of a file and checks the relations between its nodes. */
        class SceneReader {
        public:
            SceneReader(const ComponentRegistry& components, SceneDocument& document, Diagnostics& diagnostics)
                : m_components(components),
                  m_document(document),
                  m_diagnostics(diagnostics) {}

            void read(const yaml::Node& data) {
                yaml::Node rest = copy_header(data);
                for (const yaml::Node& child : data.children) {
                    if (child.key == "nodes") {
                        read_nodes(child, "nodes", m_document.nodes);
                    } else if (child.key == "on_demand" && m_document.kind == SceneFileKind::Scene) {
                        read_nodes(child, "on_demand", m_document.on_demand);
                    } else {
                        rest.children.push_back(child);
                    }
                }

                switch (m_document.kind) {
                    case SceneFileKind::Scene:
                        check(read_fields(rest, {}, ObjectView(m_document.scene), ReadMode::Replace, m_diagnostics));
                        break;
                    case SceneFileKind::Region:
                        check(read_fields(rest, {}, ObjectView(m_document.region), ReadMode::Replace, m_diagnostics));
                        break;
                    case SceneFileKind::Prefab:
                        for (const yaml::Node& child : rest.children) {
                            m_diagnostics.add(child.line, child.key, "unknown field of a prefab");
                        }

                        break;
                }

                check_nodes(data.line);
                check_regions(data.line);
                check_light_groups(data.line);
            }

        private:
            /** @brief The diagnostics already contain the problems of a failed read. */
            static void check(bool) {}

            [[nodiscard]] static yaml::Node copy_header(const yaml::Node& node) {
                yaml::Node copy;
                copy.kind   = node.kind;
                copy.key    = node.key;
                copy.value  = node.value;
                copy.quoted = node.quoted;
                copy.line   = node.line;
                return copy;
            }

            [[nodiscard]] static std::string get_path(StringView list, usize index) {
                return std::string(list) + '[' + std::to_string(index) + ']';
            }

            void read_nodes(const yaml::Node& list, StringView name, std::vector<SceneNode>& out_nodes) {
                if (list.kind != yaml::Kind::List) {
                    m_diagnostics.add(list.line, std::string(name), "expected a list");
                    return;
                }

                out_nodes.reserve(list.children.size());
                for (const yaml::Node& child : list.children) {
                    const std::string path = get_path(name, out_nodes.size());
                    read_node(child, path, out_nodes.emplace_back());
                }
            }

            void read_node(const yaml::Node& node, const std::string& path, SceneNode& out_node) {
                out_node.line   = node.line;
                yaml::Node rest = copy_header(node);
                for (const yaml::Node& child : node.children) {
                    if (child.key == "static") {
                        if (child.quoted || (child.value != "true" && child.value != "false")) {
                            m_diagnostics.add(child.line, path + ".static", "expected true or false");
                        }

                        out_node.is_static = child.value == "true";
                    } else if (child.key == "components") {
                        read_components(child, path + ".components", out_node);
                    } else if (child.key == "overrides") {
                        read_overrides(child, path + ".overrides", out_node);
                    } else {
                        rest.children.push_back(child);
                    }
                }

                check(read_fields(rest, path, ObjectView(out_node.fields), ReadMode::Replace, m_diagnostics));
                const Quat& rotation = out_node.fields.transform.rotation;
                if (std::abs(math::dot(rotation, rotation) - 1.0f) > 1e-3f) {
                    m_diagnostics.add(node.line, path + ".transform.rotation", "expected a quaternion of length one");
                }

                if (!out_node.prefab() && !out_node.overrides.empty()) {
                    m_diagnostics.add(node.line, path + ".overrides", "only instances of a prefab have overrides");
                } else if (out_node.prefab() && !out_node.components.empty()) {
                    m_diagnostics.add(
                        node.line,
                        path + ".components",
                        "an instance cannot add components to its prefab. Use overrides or a child node"
                    );
                }
            }

            /** @brief Return the type of a component that a file may contain, or null after reporting it. */
            [[nodiscard]] const Description* find_type(StringView name, u32 line, const std::string& path) {
                if (is_written_by_compiler(name)) {
                    m_diagnostics.add(line, path, "this component follows from the other fields of the node");
                    return nullptr;
                }

                const Description* const type = m_components.find(name);
                if (!type) {
                    m_diagnostics.add(line, path, "the component " + std::string(name) + " is unknown");
                }

                return type;
            }

            void read_components(const yaml::Node& map, const std::string& path, SceneNode& out_node) {
                if (map.kind != yaml::Kind::Map) {
                    m_diagnostics.add(map.line, path, "expected a map from component names to their fields");
                    return;
                }

                for (const yaml::Node& child : map.children) {
                    const std::string child_path = path + '.' + child.key;
                    out_node.components.push_back({child.key, std::make_shared<yaml::Node>(child)});
                    if (const Description* const type = find_type(child.key, child.line, child_path)) {
                        const OwnedObject object(*type);
                        check(read_fields(child, child_path, object.view(), ReadMode::Replace, m_diagnostics));
                        m_entity_users.push_back({child.line, child_path, collect_entities(object.view())});
                    }
                }
            }

            void read_overrides(const yaml::Node& list, const std::string& path, SceneNode& out_node) {
                if (list.kind != yaml::Kind::List) {
                    m_diagnostics.add(list.line, path, "expected a list");
                    return;
                }

                for (const yaml::Node& child : list.children) {
                    const std::string child_path = get_path(path, out_node.overrides.size());
                    NodeOverride&     item       = out_node.overrides.emplace_back();
                    item.line                    = child.line;
                    yaml::Node rest              = copy_header(child);
                    for (const yaml::Node& field : child.children) {
                        if (field.key == "set") {
                            item.set = std::make_shared<yaml::Node>(field);
                        } else {
                            rest.children.push_back(field);
                        }
                    }

                    check(read_fields(rest, child_path, ObjectView(item.target), ReadMode::Replace, m_diagnostics));
                    if (!item.set || item.set->kind != yaml::Kind::Map) {
                        m_diagnostics.add(child.line, child_path + ".set", "expected a map with the changed fields");
                        yaml::Node empty;
                        empty.kind = yaml::Kind::Map;
                        item.set   = std::make_shared<yaml::Node>(std::move(empty));
                        continue;
                    }

                    if (item.target.component.empty()) {
                        continue;
                    }

                    if (const auto* type = find_type(item.target.component, child.line, child_path + ".component")) {
                        // The compiler reports problems of the values together with the rest of the component.
                        const OwnedObject object(*type);
                        Diagnostics       ignored;
                        check(read_fields(*item.set, {}, object.view(), ReadMode::Merge, ignored));
                        m_entity_users.push_back({child.line, child_path + ".set", collect_entities(object.view())});
                    }
                }
            }

            /** @brief Return path and ID of all entity fields that are not null. */
            [[nodiscard]] static std::vector<std::pair<std::string, Uuid>> collect_entities(ObjectView object) {
                std::vector<std::pair<std::string, Uuid>> entities;
                visit_values(object, [&](ValueView value, const std::string& field) {
                    if (value.kind() == ValueKind::Entity && value.get_id()) {
                        entities.emplace_back(field, value.get_id());
                    }
                });
                return entities;
            }

            void check_nodes(u32 line) {
                std::map<u64, const SceneNode*> nodes;
                usize                           root_count = 0;
                for (const std::vector<SceneNode>* list : {&m_document.nodes, &m_document.on_demand}) {
                    const bool is_on_demand = list == &m_document.on_demand;
                    for (usize i = 0; i < list->size(); ++i) {
                        const SceneNode&  node = (*list)[i];
                        const std::string path = get_path(is_on_demand ? "on_demand" : "nodes", i);
                        if (!node.fields.id) {
                            m_diagnostics.add(node.line, path + ".id", "a number greater than zero is required");
                        } else if (!nodes.emplace(node.fields.id, &node).second) {
                            m_diagnostics.add(
                                node.line,
                                path + ".id",
                                "the ID " + std::to_string(node.fields.id) + " is already in use"
                            );
                        }

                        if (is_on_demand) {
                            check_on_demand(node, path);
                        }
                    }
                }

                for (const SceneNode& node : m_document.on_demand) {
                    nodes.erase(node.fields.id);
                }

                for (usize i = 0; i < m_document.nodes.size(); ++i) {
                    const SceneNode&  node = m_document.nodes[i];
                    const std::string path = get_path("nodes", i);
                    root_count += node.fields.parent ? 0 : 1;
                    if (node.fields.parent && !nodes.contains(node.fields.parent)) {
                        m_diagnostics.add(
                            node.line,
                            path + ".parent",
                            "the node " + std::to_string(node.fields.parent) + " does not exist"
                        );
                    }

                    if (m_document.kind == SceneFileKind::Prefab && !node.fields.parent
                        && (node.is_static || node.fields.transform != Transform{})) {
                        m_diagnostics.add(
                            node.line,
                            path,
                            "the root of a prefab has no transform and is not static. Set both on the instances"
                        );
                    }
                }

                check_parent_cycles(nodes);
                if (m_document.kind == SceneFileKind::Prefab && root_count != 1) {
                    m_diagnostics.add(
                        line,
                        "nodes",
                        "a prefab needs exactly one node without a parent, but has " + std::to_string(root_count)
                    );
                }

                for (const EntityUser& user : m_entity_users) {
                    for (const auto& [field, id] : user.entities) {
                        const u64 node = get_node_id(id);
                        if (!nodes.contains(node)) {
                            m_diagnostics.add(
                                user.line,
                                user.path + '.' + field,
                                node ? "the node " + std::to_string(node) + " does not exist"
                                     : "expected the ID of a node in this file"
                            );
                        }
                    }
                }
            }

            void check_on_demand(const SceneNode& node, const std::string& path) {
                if (!node.prefab()) {
                    m_diagnostics.add(node.line, path + ".prefab", "a value is required");
                }

                if (node.fields.parent || node.is_static || node.fields.transform != Transform{}
                    || node.fields.persistent != Persistence::None) {
                    m_diagnostics
                        .add(node.line, path, "an on-demand object has only an ID, a name, a prefab and overrides");
                }
            }

            void check_parent_cycles(const std::map<u64, const SceneNode*>& nodes) {
                std::set<u64> finished;
                for (usize i = 0; i < m_document.nodes.size(); ++i) {
                    std::set<u64> chain;
                    u64           id = m_document.nodes[i].fields.id;
                    while (id && !finished.contains(id)) {
                        if (!chain.insert(id).second) {
                            m_diagnostics.add(
                                m_document.nodes[i].line,
                                get_path("nodes", i) + ".parent",
                                "the node is its own ancestor"
                            );
                            break;
                        }

                        const auto it = nodes.find(id);
                        id            = it != nodes.end() ? it->second->fields.parent : 0;
                    }

                    finished.insert(chain.begin(), chain.end());
                }
            }

            void check_light_groups(u32 line) {
                const std::vector<std::string>& groups = m_document.scene.light_groups;
                if (groups.size() > world::LightGroupNames::MAX_COUNT) {
                    m_diagnostics.add(line, "light_groups", "a scene has at most 6 light groups");
                }

                std::set<std::string> names;
                for (usize i = 0; i < groups.size(); ++i) {
                    if (groups[i].empty() || !names.insert(groups[i]).second) {
                        m_diagnostics.add(line, get_path("light_groups", i), "a light group needs a name of its own");
                    }
                }
            }

            void check_regions(u32 line) {
                std::set<std::string> names;
                std::set<Uuid>        files;
                for (usize i = 0; i < m_document.scene.regions.size(); ++i) {
                    const RegionEntrySource& region = m_document.scene.regions[i];
                    if (!names.insert(region.name).second || !files.insert(region.file.uuid()).second) {
                        m_diagnostics
                            .add(line, get_path("regions", i), "the scene has two regions with this name or file");
                    }
                }

                for (usize i = 0; i < m_document.region.bounds.size(); ++i) {
                    const RegionBox& box = m_document.region.bounds[i];
                    if (!(box.min.x < box.max.x && box.min.y < box.max.y && box.min.z < box.max.z)) {
                        m_diagnostics.add(line, get_path("bounds", i), "the minimum must be less than the maximum");
                    }
                }
            }

        private:
            struct EntityUser {
                u32                                       line = 0;
                std::string                               path;
                std::vector<std::pair<std::string, Uuid>> entities;
            };

            const ComponentRegistry& m_components;
            SceneDocument&           m_document;
            Diagnostics&             m_diagnostics;
            std::vector<EntityUser>  m_entity_users; ///< Checked once all nodes are known.
        };

        [[nodiscard]] yaml::Node make_list(StringView key) {
            yaml::Node list;
            list.kind = yaml::Kind::List;
            list.key  = std::string(key);
            return list;
        }

        [[nodiscard]] bool to_node(const SceneNode& source, yaml::Node& out_node, Diagnostics& diagnostics) {
            NodeFieldsSource fields = source.fields;
            if (!write_fields(ObjectView(fields), out_node, diagnostics)) {
                return false;
            }

            if (source.is_static) {
                yaml::Node value;
                value.key   = "static";
                value.value = "true";
                out_node.children.push_back(std::move(value));
            }

            if (!source.components.empty()) {
                yaml::Node map;
                map.kind = yaml::Kind::Map;
                map.key  = "components";
                for (const NodeComponent& component : source.components) {
                    map.children.push_back(*component.fields);
                    map.children.back().key = component.type;
                }

                out_node.children.push_back(std::move(map));
            }

            if (!source.overrides.empty()) {
                yaml::Node list = make_list("overrides");
                for (const NodeOverride& item : source.overrides) {
                    OverrideFieldsSource target = item.target;
                    if (!write_fields(ObjectView(target), list.children.emplace_back(), diagnostics)) {
                        return false;
                    }

                    list.children.back().children.push_back(*item.set);
                    list.children.back().children.back().key = "set";
                }

                out_node.children.push_back(std::move(list));
            }

            return true;
        }

    } // namespace

    StringView get_type_name(SceneFileKind kind) noexcept {
        switch (kind) {
            case SceneFileKind::Scene:
                return "wmoge.world.Scene";
            case SceneFileKind::Region:
                return "wmoge.world.Region";
            case SceneFileKind::Prefab:
                break;
        }

        return "wmoge.world.Prefab";
    }

    bool read_scene(
        const Document&          file,
        SceneFileKind            kind,
        const ComponentRegistry& components,
        SceneDocument&           out_document,
        Diagnostics&             diagnostics
    ) {
        out_document      = {};
        out_document.kind = kind;
        const usize count = diagnostics.items.size();
        yaml::Node  empty;
        empty.kind = yaml::Kind::Map;
        SceneReader(components, out_document, diagnostics).read(file.data() ? *file.data() : empty);
        return diagnostics.items.size() == count;
    }

    bool write_scene(
        const SceneDocument& document,
        asset::AssetId       id,
        TextFormat           format,
        std::string&         out_text,
        Diagnostics&         diagnostics
    ) {
        yaml::Node data;
        data.kind = yaml::Kind::Map;
        if (document.kind == SceneFileKind::Scene) {
            SceneFieldsSource fields = document.scene;
            if (!write_fields(ObjectView(fields), data, diagnostics)) {
                return false;
            }
        } else if (document.kind == SceneFileKind::Region) {
            RegionFieldsSource fields = document.region;
            if (!write_fields(ObjectView(fields), data, diagnostics)) {
                return false;
            }
        }

        for (const std::vector<SceneNode>* nodes : {&document.nodes, &document.on_demand}) {
            if (nodes->empty()) {
                continue;
            }

            yaml::Node list = make_list(nodes == &document.nodes ? "nodes" : "on_demand");
            for (const SceneNode& node : *nodes) {
                if (!to_node(node, list.children.emplace_back(), diagnostics)) {
                    return false;
                }
            }

            data.children.push_back(std::move(list));
        }

        return write_document(
            {.type = get_type_name(document.kind), .id = id.uuid(), .data_node = &data},
            format,
            out_text,
            diagnostics
        );
    }

} // namespace wmoge::scene_tools
