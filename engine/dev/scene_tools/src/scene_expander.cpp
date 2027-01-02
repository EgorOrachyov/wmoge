// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_expander_internal.hpp"

#include <wmoge/serialization_tools/document.hpp>
#include <wmoge/serialization_tools/node_id.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <algorithm>

namespace wmoge::scene_tools::detail {

    using namespace reflection;
    using serialization_tools::ReadMode;

    namespace {

        /** @brief Limits files whose nested prefabs multiply. */
        constexpr usize MAX_NODES = 1'000'000;

        /** @brief Largest cosine between axes that still counts as rounding. */
        constexpr f32 MAX_SHEAR = 1e-3f;

        /** @brief First byte of the ID of an expanded node, which is zero for numbers in files. */
        constexpr u8 ENTITY_MARK = 0xFF;

        [[nodiscard]] std::string get_location(StringView list, usize index) {
            return std::string(list) + '[' + std::to_string(index) + ']';
        }

        [[nodiscard]] std::string join(const std::vector<u64>& path) {
            std::string text = "[";
            for (const u64 node : path) {
                text += (text.size() > 1 ? ", " : "") + std::to_string(node);
            }

            return text + ']';
        }

        [[nodiscard]] const SceneNode* find_root(const SceneDocument& prefab) {
            const auto it =
                std::ranges::find_if(prefab.nodes, [](const SceneNode& node) { return !node.fields.parent; });
            return it != prefab.nodes.end() ? &*it : nullptr;
        }

    } // namespace

    Uuid make_entity_id(u32 node) noexcept {
        Uuid id     = serialization_tools::make_node_id(node);
        id.bytes[0] = ENTITY_MARK;
        return id;
    }

    u32 get_entity_node(const Uuid& id) noexcept {
        Uuid number     = id;
        number.bytes[0] = 0;
        return id.bytes[0] == ENTITY_MARK ? static_cast<u32>(serialization_tools::get_node_id(number)) : NO_NODE;
    }

    u32 get_root(const std::vector<ExpandedNode>& nodes, u32 node) noexcept {
        while (nodes[node].parent != NO_NODE) {
            node = nodes[node].parent;
        }

        return node;
    }

    Persistence get_persistence(const CompilerDesc& desc, const SceneNode& node) {
        std::set<asset::AssetId> visited;
        const SceneNode*         current = &node;
        while (current && current->fields.persistent == Persistence::None && current->prefab()
               && visited.insert(current->prefab()).second) {
            const auto prefab = desc.find_file(current->prefab(), SceneFileKind::Prefab);
            current           = prefab ? find_root(*prefab->document) : nullptr;
        }

        return current ? current->fields.persistent : Persistence::None;
    }

    bool SceneExpander::expand_file() {
        Scope& scope = *m_scopes.emplace_back(std::make_unique<Scope>());
        scope.file   = m_file;
        expand_nodes(scope, m_file.document->nodes, "nodes", NO_NODE);

        const usize first_on_demand = m_nodes.size();
        expand_nodes(scope, m_file.document->on_demand, "on_demand", NO_NODE);
        for (usize i = first_on_demand; i < m_nodes.size(); ++i) {
            m_nodes[i].is_on_demand = true;
            if (m_nodes[i].parent == NO_NODE) {
                m_nodes[i].persistent = Persistence::Roaming;
            }
        }

        return finish();
    }

    bool SceneExpander::expand_instance(const SceneNode& node) {
        Scope& scope = *m_scopes.emplace_back(std::make_unique<Scope>());
        scope.file   = m_file;
        m_is_single  = true;
        add_node(scope, node, "node " + std::to_string(node.fields.id), NO_NODE);
        if (!m_nodes.empty()) {
            m_nodes.front().local = {};
        }

        return finish();
    }

    void SceneExpander::expand_nodes(Scope& scope, const std::vector<SceneNode>& nodes, StringView list, u32 root) {
        // Add the ancestors of each node first. The reader has rejected cycles.
        std::unordered_map<u64, usize> indices;
        for (usize i = 0; i < nodes.size(); ++i) {
            indices.emplace(nodes[i].fields.id, i);
        }

        std::vector<usize> chain;
        for (usize i = 0; i < nodes.size(); ++i) {
            for (usize current = i; !scope.nodes.contains(nodes[current].fields.id);) {
                chain.push_back(current);
                const u64 parent = nodes[current].fields.parent;
                if (!parent) {
                    break;
                }

                current = indices.at(parent);
            }

            for (; !chain.empty(); chain.pop_back()) {
                const usize index = chain.back();
                add_node(scope, nodes[index], get_location(list, index), nodes[index].fields.parent ? NO_NODE : root);
                if (m_is_too_large) {
                    return;
                }
            }
        }
    }

    void SceneExpander::add_node(Scope& scope, const SceneNode& node, const std::string& location, u32 root) {
        u32 index = root;
        if (root == NO_NODE) {
            if (m_nodes.size() == MAX_NODES) {
                m_is_too_large = true;
                add_problem(node.line, location, "the file has more than " + std::to_string(MAX_NODES) + " nodes");
                return;
            }

            index                  = static_cast<u32>(m_nodes.size());
            const u64     parent   = m_is_single && !scope.parent ? 0 : node.fields.parent;
            ExpandedNode& expanded = m_nodes.emplace_back();
            expanded.parent        = parent ? scope.nodes.at(parent) : NO_NODE;
            expanded.path          = scope.path;
            expanded.local         = node.fields.transform;
            expanded.is_static     = node.is_static;
            expanded.persistent    = node.fields.persistent;
            expanded.source        = &node;
            expanded.is_direct     = !scope.parent;
            expanded.line          = scope.parent ? scope.line : node.line;
            expanded.location      = scope.parent ? scope.location : location;

            // The root of a spawned prefab gets its ID from outside, and its parts add their paths to it.
            const bool is_spawned_root =
                !scope.parent && !parent && (m_is_single || scope.file.document->kind == SceneFileKind::Prefab);
            if (!is_spawned_root) {
                expanded.path.push_back(node.fields.id);
            }
        } else if (m_nodes[root].persistent == Persistence::None) {
            m_nodes[root].persistent = node.fields.persistent;
        }

        scope.nodes.emplace(node.fields.id, index);
        for (const NodeComponent& component : node.components) {
            m_values.push_back(
                {.scope     = &scope,
                 .node      = &node,
                 .location  = location + ".components." + component.type,
                 .target    = index,
                 .component = &component}
            );
        }

        if (!node.prefab()) {
            return;
        }

        add_prefab(scope, node, location, index);
        for (usize i = 0; i < node.overrides.size(); ++i) {
            m_values.push_back(
                {.scope    = &scope,
                 .node     = &node,
                 .location = get_location(location + ".overrides", i),
                 .target   = index,
                 .item     = &node.overrides[i]}
            );
        }
    }

    void SceneExpander::add_prefab(Scope& scope, const SceneNode& node, const std::string& location, u32 target) {
        std::string chain;
        for (const Scope* outer = &scope; outer; outer = outer->parent) {
            chain = std::string(outer->file.path) + (chain.empty() ? "" : " -> ") + chain;
            if (outer->file.id == node.prefab()) {
                report(
                    scope,
                    node.line,
                    location + ".prefab",
                    "a prefab contains itself: " + chain + " -> " + std::string(outer->file.path)
                );
                return;
            }
        }

        const auto file = m_desc.find_file(node.prefab(), SceneFileKind::Prefab);
        if (!file) {
            report(scope, node.line, location + ".prefab", "the prefab does not exist or has problems");
            return;
        }

        Scope& inner = *m_scopes.emplace_back(std::make_unique<Scope>());
        inner.file   = *file;
        inner.parent = &scope;
        inner.path   = scope.path;
        if (!m_is_single || scope.parent) {
            inner.path.push_back(node.fields.id);
        }

        inner.line     = scope.parent ? scope.line : node.line;
        inner.location = scope.parent ? scope.location : location;
        scope.children.emplace(node.fields.id, &inner);
        expand_nodes(inner, file->document->nodes, "nodes", target);
    }

    bool SceneExpander::finish() {
        if (!m_reported.empty()) {
            return false;
        }

        for (const ValueSource& value : m_values) {
            if (value.component) {
                apply_component(value);
            } else {
                apply_override(value);
            }
        }

        for (ExpandedNode& node : m_nodes) {
            std::ranges::sort(node.components, {}, [](const ExpandedComponent& component) {
                return component.type->name;
            });
        }

        check_persistence();
        compute_transforms();
        return m_reported.empty();
    }

    void SceneExpander::apply_component(const ValueSource& source) {
        // The reader has reported everything that could go wrong here.
        const Description* const type      = m_desc.components.find(source.component->type);
        ExpandedComponent&       component = m_nodes[source.target].components.emplace_back();
        component.type                     = type;
        component.object                   = std::make_unique<OwnedObject>(*type);
        Diagnostics problems;
        if (!read_fields(*source.component->fields, {}, component.object->view(), ReadMode::Replace, problems)) {
            report(*source.scope, source.node->line, source.location, "the component has invalid fields");
        }

        resolve_entities(source, component.object->view(), source.location);
    }

    void SceneExpander::apply_override(const ValueSource& source) {
        const NodeOverride&     item  = *source.item;
        const std::vector<u64>& path  = item.target.node;
        const Scope*            scope = source.scope->children.at(source.node->fields.id);
        for (usize i = 0; scope && i + 1 < path.size(); ++i) {
            const auto it = scope->children.find(path[i]);
            scope         = it != scope->children.end() ? it->second : nullptr;
        }

        const auto target = scope ? scope->nodes.find(path.back()) : std::unordered_map<u64, u32>::const_iterator{};
        if (!scope || target == scope->nodes.end()) {
            report(*source.scope, item.line, source.location, "the prefab has no node " + join(path));
            return;
        }

        std::vector<ExpandedComponent>& components = m_nodes[target->second].components;
        const auto component = std::ranges::find_if(components, [&](const ExpandedComponent& candidate) {
            return candidate.type->name == item.target.component;
        });
        if (component == components.end()) {
            report(
                *source.scope,
                item.line,
                source.location,
                "the node " + join(path) + " has no component " + item.target.component
                    + ". Overrides change only values"
            );
            return;
        }

        Diagnostics problems;
        if (!read_fields(*item.set, source.location + ".set", component->object->view(), ReadMode::Merge, problems)) {
            for (const serialization_tools::Diagnostic& problem : problems.items) {
                report(*source.scope, problem.line, problem.path, problem.message);
            }
        }

        resolve_entities(source, component->object->view(), source.location + ".set");
    }

    void SceneExpander::resolve_entities(const ValueSource& source, ObjectView object, const std::string& location) {
        visit_values(object, [&](ValueView value, const std::string& field) {
            if (value.kind() != ValueKind::Entity || !value.get_id() || get_entity_node(value.get_id()) != NO_NODE) {
                return;
            }

            const u64  id   = serialization_tools::get_node_id(value.get_id());
            const auto it   = source.scope->nodes.find(id);
            const u32  root = get_root(m_nodes, source.target);
            if (it == source.scope->nodes.end()
                || (get_root(m_nodes, it->second) != root && can_leave_file(m_nodes[root], m_file.document->kind))) {
                report(
                    *source.scope,
                    source.item ? source.item->line : source.node->line,
                    location + '.' + field,
                    "the object refers to the node " + std::to_string(id)
                        + " outside of its prefab. Use a field of type object"
                );
                return;
            }

            value.set_id(make_entity_id(it->second));
        });
    }

    void SceneExpander::check_persistence() {
        for (const ExpandedNode& node : m_nodes) {
            if (node.persistent == Persistence::Roaming && node.parent != NO_NODE) {
                report(
                    node,
                    ".persistent",
                    "the object " + join(node.path) + " is part of another one and cannot be roaming"
                );
            }
        }
    }

    void SceneExpander::compute_transforms() {
        const bool is_spawned = m_is_single || m_file.document->kind == SceneFileKind::Prefab;
        for (ExpandedNode& node : m_nodes) {
            const ExpandedNode* const parent = node.parent != NO_NODE ? &m_nodes[node.parent] : nullptr;
            node.is_moving                   = is_spawned || !node.is_static || (parent && parent->is_moving);
            node.world_matrix                = math::to_affine(node.local);
            node.world                       = node.local;
            if (!parent) {
                continue;
            }

            node.world_matrix = parent->world_matrix * node.world_matrix;
            if (const auto world = math::try_decompose(node.world_matrix, MAX_SHEAR)) {
                node.world = *world;
            } else {
                report(
                    node,
                    ".transform",
                    "the parents of the node " + join(node.path)
                        + " scale it unevenly or to zero, which a transform cannot store"
                );
            }
        }
    }

    std::vector<ObjectReference> SceneExpander::collect_object_references() const {
        std::vector<ObjectReference> references;
        for (usize i = 0; i < m_nodes.size(); ++i) {
            for (const ExpandedComponent& component : m_nodes[i].components) {
                visit_values(component.object->view(), [&](ValueView value, const std::string& field) {
                    if (value.kind() == ValueKind::Object && value.get_id()) {
                        references.push_back(
                            {.node   = static_cast<u32>(i),
                             .field  = std::string(component.type->name) + '.' + field,
                             .target = schema::ObjectId(value.get_id())}
                        );
                    }
                });
            }
        }

        return references;
    }

    void SceneExpander::report(const Scope& scope, u32 line, const std::string& location, const std::string& message) {
        if (!scope.parent) {
            add_problem(line, location, message);
            return;
        }

        add_problem(
            scope.line,
            scope.location,
            "in " + std::string(scope.file.path) + ':' + std::to_string(line) + ": " + location + ": " + message
        );
    }

    void SceneExpander::report(const ExpandedNode& node, const std::string& field, const std::string& message) {
        add_problem(node.line, node.is_direct ? node.location + field : node.location, message);
    }

    void SceneExpander::add_problem(u32 line, const std::string& path, const std::string& message) {
        if (m_reported.emplace(line, path, message).second) {
            m_diagnostics.add(line, path, message);
        }
    }

} // namespace wmoge::scene_tools::detail
