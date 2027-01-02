// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/scene_tools/scene_compiler.hpp>

#include "light_bake_internal.hpp"
#include "scene_expander_internal.hpp"

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/world/object_id.hpp>

#include <algorithm>
#include <cstring>
#include <map>

namespace wmoge::scene_tools {

    using namespace detail;
    using namespace reflection;

    namespace {

        /** @brief Converts expanded nodes to blocks of components. */
        class EntityWriter {
        public:
            EntityWriter(
                const std::vector<ExpandedNode>& nodes,
                world::EntityDataSource&         data,
                Diagnostics&                     diagnostics
            )
                : m_nodes(nodes),
                  m_data(data),
                  m_diagnostics(diagnostics) {}

            /** @brief Write nodes in groups with equal components. The first one becomes the first entity. */
            void write(const std::vector<u32>& selection) {
                using Archetype = std::vector<StringView>;
                std::vector<std::vector<u32>> groups;
                std::map<Archetype, usize>    indices;
                for (const u32 node : selection) {
                    Archetype archetype;
                    for (const ExpandedComponent& component : m_nodes[node].components) {
                        archetype.push_back(component.type->name);
                    }

                    const auto [it, is_new] = indices.emplace(std::move(archetype), groups.size());
                    if (is_new) {
                        groups.emplace_back();
                    }

                    groups[it->second].push_back(node);
                }

                m_entities.assign(m_nodes.size(), 0);
                u32 count = 0;
                for (const std::vector<u32>& group : groups) {
                    for (const u32 node : group) {
                        m_entities[node] = ++count;
                    }
                }

                for (const std::vector<u32>& group : groups) {
                    world::EntityBlockSource& block = m_data.blocks.emplace_back();
                    block.entity_count              = static_cast<u32>(group.size());
                    const usize column_count        = m_nodes[group.front()].components.size();
                    for (usize column = 0; column < column_count; ++column) {
                        write_column(group, column, block.columns.emplace_back());
                    }
                }
            }

            /** @brief Return the index of the entity in the written data, counted from zero. */
            [[nodiscard]] u32 get_entity(u32 node) const noexcept { return m_entities[node] - 1; }

        private:
            void write_column(const std::vector<u32>& group, usize column, world::ComponentColumnSource& out_column) {
                const Description&  description = *m_nodes[group.front()].components[column].type;
                const schema::Type& type        = description.cooked();
                out_column.type                 = std::string(description.name);
                out_column.layout               = type.layout;
                if (description.members.empty()) {
                    return;
                }

                collect_references(type.fields, 0, out_column);
                out_column.values.resize(group.size() * type.size);
                for (usize i = 0; i < group.size(); ++i) {
                    const ObjectView object = m_nodes[group[i]].components[column].object->view();
                    write_value(m_nodes[group[i]], object, type, &out_column.values[i * type.size], out_column);
                }
            }

            static void
            collect_references(Span<const schema::Field> fields, u32 base, world::ComponentColumnSource& out_column) {
                for (const schema::Field& field : fields) {
                    collect_references(field, base + field.offset, out_column);
                }
            }

            static void
            collect_references(const schema::Field& field, u32 at, world::ComponentColumnSource& out_column) {
                switch (field.kind) {
                    case schema::Kind::Asset:
                        out_column.asset_references.push_back(at);
                        break;
                    case schema::Kind::Entity:
                        out_column.entity_references.push_back(at);
                        break;
                    case schema::Kind::Record:
                        collect_references(field.children, at, out_column);
                        break;
                    case schema::Kind::Optional:
                        collect_references(field.children.front(), at, out_column);
                        break;
                    case schema::Kind::Fixed:
                        for (u32 i = 0; i < field.count; ++i) {
                            collect_references(
                                field.children.front(),
                                at + i * field.children.front().size,
                                out_column
                            );
                        }

                        break;
                    default:
                        break;
                }
            }

            void write_value(
                const ExpandedNode&                 node,
                ObjectView                          object,
                const schema::Type&                 type,
                u8*                                 out_value,
                const world::ComponentColumnSource& column
            ) {
                const auto find_entity = [&](const Uuid& id) -> u64 {
                    const u32 target = get_entity_node(id);
                    return target != NO_NODE ? m_entities[target] : 0;
                };
                std::vector<byte> block;
                Diagnostics       problems;
                if (!serialization_tools::cook_component(object, find_entity, block, problems)) {
                    for (const serialization_tools::Diagnostic& problem : problems.items) {
                        const std::string field = std::string(object.type().name) + '.' + problem.path;
                        // Only roaming and on-demand objects are missing, because the expander found all others.
                        const bool is_entity = problem.message == "the entity is not part of the scene";
                        m_diagnostics.add(
                            node.line,
                            node.location,
                            field + ": "
                                + (is_entity ? "the target can leave this file. Use a field of type object"
                                             : problem.message)
                        );
                    }

                    return;
                }

                schema::BlockHeader header;
                std::memcpy(&header, block.data(), sizeof(header));
                const usize root = sizeof(header) + header.asset_count * sizeof(schema::AssetRecord);
                std::memcpy(out_value, block.data() + root, type.size);
                if (!header.asset_count) {
                    return;
                }

                std::vector<u64>            assets;
                const std::vector<AssetRef> references = collect_asset_refs(object);
                for (u32 i = 0; i < header.asset_count; ++i) {
                    schema::AssetRecord record;
                    std::memcpy(&record, block.data() + sizeof(header) + i * sizeof(record), sizeof(record));
                    const auto it = std::ranges::find(references, record.id, &AssetRef::id);
                    assets.push_back(add_asset(record, it->on_demand));
                }

                for (const u32 offset : column.asset_references) {
                    u64 index = 0;
                    std::memcpy(&index, out_value + offset, sizeof(index));
                    if (index) {
                        std::memcpy(out_value + offset, &assets[index - 1], sizeof(index));
                    }
                }
            }

            /** @brief Return the one-based index of an asset. */
            [[nodiscard]] u64 add_asset(const schema::AssetRecord& record, bool on_demand) {
                const auto [it, is_new] =
                    m_assets.emplace(std::pair(record.id, record.type.hash()), m_data.assets.size());
                if (is_new) {
                    world::ComponentAsset& asset = m_data.assets.emplace_back();
                    asset.id                     = record.id;
                    asset.type                   = record.type.hash();
                    asset.on_demand              = true;
                }

                world::ComponentAsset& asset = m_data.assets[it->second];
                asset.on_demand              = asset.on_demand && on_demand;
                return it->second + 1;
            }

        private:
            const std::vector<ExpandedNode>&      m_nodes;
            world::EntityDataSource&              m_data;
            Diagnostics&                          m_diagnostics;
            std::vector<u32>                      m_entities; ///< One-based entity of each node, or zero.
            std::map<std::pair<Uuid, u64>, usize> m_assets;
        };

        template<typename Source>
        [[nodiscard]] Source& add_component(ExpandedNode& node) {
            const Description& type = schema_tools::description_of<Source>();
            const auto position     = std::ranges::upper_bound(node.components, type.name, {}, [](const auto& item) {
                return item.type->name;
            });
            const auto component    = node.components.insert(position, ExpandedComponent{});
            component->type         = &type;
            component->object       = std::make_unique<OwnedObject>(type);
            return *static_cast<Source*>(component->object->view().data());
        }

        /** @brief Add the components that follow from the structure. IDs of spawned objects are set at runtime. */
        void
        add_world_components(ExpandedNode& node, const std::vector<ExpandedNode>& nodes, const asset::AssetId* file) {
            add_component<world::Transform>(node).value = node.world;
            if (node.parent != NO_NODE && nodes[node.parent].is_moving) {
                world::ParentSource& parent = add_component<world::ParentSource>(node);
                parent.entity               = make_entity_id(node.parent);
                parent.local                = node.local;
            }

            if (!node.is_moving) {
                static_cast<void>(add_component<world::Static>(node));
            }

            if (node.persistent != Persistence::None) {
                auto& object = add_component<world::PersistentObject>(node);
                object.id    = file ? world::make_object_id(file->uuid(), node.path) : schema::ObjectId();
            }
        }

        [[nodiscard]] bool needs_own_prefab(const CompilerDesc& desc, const SceneNode& node) {
            if (!node.overrides.empty()) {
                return true;
            }

            // Spawned objects are persistent only if their prefab has the component.
            SceneNode unmarked;
            unmarked.fields.prefab = node.fields.prefab;
            return get_persistence(desc, unmarked) == Persistence::None;
        }

        [[nodiscard]] world::SpawnRecordSource
        make_spawn_record(const CompilerDesc& desc, const SceneFile& file, const ExpandedNode& node) {
            const SceneNode&     source = *node.source;
            const asset::AssetId prefab =
                needs_own_prefab(desc, source) ? make_instance_id(file.id, source.fields.id) : source.prefab();
            world::SpawnRecordSource record;
            record.id        = world::make_object_id(file.id.uuid(), node.path);
            record.prefab    = schema::AssetRefSource<world::Prefab>(prefab.uuid());
            record.transform = node.world;
            return record;
        }

        /** @brief Report names of light groups that the scene file does not list. */
        void check_light_groups(std::vector<ExpandedNode>& nodes, const SceneFile& scene, Diagnostics& diagnostics) {
            find_unknown_light_groups(
                nodes,
                scene.document->scene.light_groups,
                [&](const ExpandedNode& node, const std::string& name) {
                    diagnostics.add(node.line, node.location, "the scene has no light group '" + name + "'");
                }
            );
        }

        /** @brief Write all nodes that belong to the file permanently, with the list of persistent ones. */
        void write_entities(
            const SceneFile&                      file,
            std::vector<ExpandedNode>&            nodes,
            const std::vector<u32>&               selection,
            world::EntityDataSource&              out_data,
            std::vector<world::PersistentEntity>& out_persistent,
            Diagnostics&                          diagnostics
        ) {
            warn_about_moving_lights(file, nodes);
            set_light_bakes(file.id, nodes);
            for (const u32 node : selection) {
                add_world_components(nodes[node], nodes, &file.id);
            }

            EntityWriter writer(nodes, out_data, diagnostics);
            writer.write(selection);
            for (const u32 node : selection) {
                if (nodes[node].persistent != Persistence::None) {
                    out_persistent.push_back(
                        {.entity = writer.get_entity(node),
                         .id     = world::make_object_id(file.id.uuid(), nodes[node].path)}
                    );
                }
            }
        }

        /** @brief Collect the IDs of persistent objects and report the ones that appear twice. */
        void add_objects(
            const SceneFile&                 file,
            const std::vector<ExpandedNode>& nodes,
            std::map<schema::ObjectId, u32>& objects,
            Diagnostics&                     diagnostics
        ) {
            for (const ExpandedNode& node : nodes) {
                if (node.persistent != Persistence::None
                    && !objects.emplace(world::make_object_id(file.id.uuid(), node.path), node.line).second) {
                    diagnostics.add(
                        node.line,
                        node.location,
                        "the ID of this object is equal to another one. Change the ID of the node"
                    );
                }
            }
        }

        void write_prefab(
            asset::AssetId             id,
            std::vector<ExpandedNode>& nodes,
            world::PrefabSource&       out_prefab,
            Diagnostics&               diagnostics
        ) {
            set_light_bakes(id, nodes);
            std::vector<u32> selection(nodes.size());
            for (u32 i = 0; i < selection.size(); ++i) {
                selection[i] = i;
                add_world_components(nodes[i], nodes, nullptr);
            }

            EntityWriter writer(nodes, out_prefab.entities, diagnostics);
            writer.write(selection);
            for (const u32 node : selection) {
                if (nodes[node].persistent != Persistence::None) {
                    out_prefab.persistent.push_back({.entity = writer.get_entity(node), .path = nodes[node].path});
                }
            }
        }

    } // namespace

    asset::AssetId make_instance_id(asset::AssetId file, u64 node) {
        return cooking::make_derived_id(file, "instance", std::to_string(node));
    }

    std::vector<const SceneNode*> find_changed_instances(const CompilerDesc& desc, const SceneFile& file) {
        std::vector<const SceneNode*> instances;
        if (file.document->kind == SceneFileKind::Region) {
            for (const SceneNode& node : file.document->nodes) {
                if (node.prefab() && !node.fields.parent && get_persistence(desc, node) == Persistence::Roaming
                    && needs_own_prefab(desc, node)) {
                    instances.push_back(&node);
                }
            }
        }

        for (const SceneNode& node : file.document->on_demand) {
            if (needs_own_prefab(desc, node)) {
                instances.push_back(&node);
            }
        }

        return instances;
    }

    bool compile_region(
        const CompilerDesc&  desc,
        const SceneFile&     file,
        world::RegionSource& out_region,
        Diagnostics&         diagnostics
    ) {
        out_region = {};
        SceneExpander expander(desc, file, diagnostics);
        if (!expander.expand_file()) {
            return false;
        }

        std::vector<ExpandedNode>&      nodes = expander.get_nodes();
        std::map<schema::ObjectId, u32> objects;
        add_objects(file, nodes, objects, diagnostics);
        std::vector<u32> selection;
        for (u32 i = 0; i < nodes.size(); ++i) {
            const ExpandedNode& node = nodes[i];
            const ExpandedNode& root = nodes[get_root(nodes, i)];
            if (!can_leave_file(root, SceneFileKind::Region)) {
                selection.push_back(i);
            } else if (&node == &root) {
                if (!node.source->prefab()) {
                    diagnostics.add(node.line, node.location, "a roaming object must be an instance of a prefab");
                } else {
                    out_region.roaming.push_back(make_spawn_record(desc, file, node));
                }
            } else if (node.is_direct) {
                diagnostics.add(node.line, node.location, "a roaming object can contain only the nodes of its prefab");
            }
        }

        write_entities(file, nodes, selection, out_region.entities, out_region.persistent, diagnostics);
        return diagnostics.empty();
    }

    bool compile_scene(
        const CompilerDesc& desc,
        const SceneFile&    file,
        world::SceneSource& out_scene,
        Diagnostics&        diagnostics
    ) {
        out_scene = {};
        SceneExpander expander(desc, file, diagnostics);
        if (!expander.expand_file()) {
            return false;
        }

        std::vector<ExpandedNode>&      nodes = expander.get_nodes();
        std::map<schema::ObjectId, u32> objects;
        add_objects(file, nodes, objects, diagnostics);
        check_light_groups(nodes, file, diagnostics);
        out_scene.light_groups = file.document->scene.light_groups;

        // Regions are cooked on their own. Here only the objects matter that connect them. Report all problems found on
        // the way, because regions of a scene that fails are not cooked.
        struct Reference {
            u32              line = 0;
            std::string      path;
            std::string      message;
            schema::ObjectId target;
        };

        std::vector<Reference> references;
        for (const ObjectReference& reference : expander.collect_object_references()) {
            const ExpandedNode& node = nodes[reference.node];
            references.push_back({node.line, node.location, reference.field, reference.target});
        }

        for (usize i = 0; i < file.document->scene.regions.size(); ++i) {
            const RegionEntrySource& entry  = file.document->scene.regions[i];
            const std::string        path   = "regions[" + std::to_string(i) + ']';
            const auto               region = desc.find_file(asset::AssetId(entry.file.uuid()), SceneFileKind::Region);
            Diagnostics              problems;
            std::optional<SceneExpander> contents;
            if (region) {
                contents.emplace(desc, *region, problems);
            }

            if (!region) {
                diagnostics.add(0, path, "the region " + entry.name + " does not exist or has problems");
                continue;
            }

            const asset::AssetId owner(region->document->region.scene.uuid());
            if (owner && owner != file.id) {
                problems.add(0, "scene", "the region names another scene");
            }

            const std::string prefix = "in " + std::string(region->path) + ':';
            if (contents->expand_file()) {
                add_objects(*region, contents->get_nodes(), objects, problems);
                check_light_groups(contents->get_nodes(), file, problems);
            }

            for (const serialization_tools::Diagnostic& problem : problems.items) {
                diagnostics
                    .add(0, path, prefix + std::to_string(problem.line) + ": " + problem.path + ": " + problem.message);
            }

            if (!problems.empty()) {
                continue;
            }

            for (const ObjectReference& reference : contents->collect_object_references()) {
                const ExpandedNode& node = contents->get_nodes()[reference.node];
                references.push_back(
                    {0,
                     path,
                     prefix + std::to_string(node.line) + ": " + node.location + ": " + reference.field,
                     reference.target}
                );
            }

            world::SceneRegionSource& out_entry = out_scene.regions.emplace_back();
            out_entry.name                      = entry.name;
            out_entry.region                    = schema::AssetRefSource<world::Region>(entry.file.uuid());
            out_entry.load_at_start             = entry.load == RegionLoad::Start;
            for (const RegionBox& box : region->document->region.bounds) {
                out_entry.bounds.push_back({.min = box.min, .max = box.max});
            }
        }

        if (!diagnostics.empty()) {
            return false;
        }

        for (const Reference& reference : references) {
            if (!objects.contains(reference.target)) {
                diagnostics.add(
                    reference.line,
                    reference.path,
                    reference.message + ": the target is not a persistent object of this scene"
                );
            }
        }

        std::vector<u32> selection;
        for (u32 i = 0; i < nodes.size(); ++i) {
            if (!nodes[i].is_on_demand) {
                selection.push_back(i);
            } else if (nodes[i].parent == NO_NODE) {
                out_scene.on_demand.push_back(make_spawn_record(desc, file, nodes[i]));
            }
        }

        write_entities(file, nodes, selection, out_scene.entities, out_scene.persistent, diagnostics);
        return diagnostics.empty();
    }

    bool compile_prefab(
        const CompilerDesc&  desc,
        const SceneFile&     file,
        world::PrefabSource& out_prefab,
        Diagnostics&         diagnostics
    ) {
        out_prefab = {};
        SceneExpander expander(desc, file, diagnostics);
        if (expander.expand_file()) {
            write_prefab(file.id, expander.get_nodes(), out_prefab, diagnostics);
        }

        return diagnostics.empty();
    }

    bool compile_instance(
        const CompilerDesc&  desc,
        const SceneFile&     file,
        const SceneNode&     node,
        world::PrefabSource& out_prefab,
        Diagnostics&         diagnostics
    ) {
        out_prefab = {};
        SceneExpander expander(desc, file, diagnostics);
        if (expander.expand_instance(node)) {
            // The object is spawned with an ID, even if its prefab leaves that to the instance.
            ExpandedNode& root = expander.get_nodes().front();
            if (root.persistent == Persistence::None) {
                root.persistent = Persistence::Roaming;
            }

            write_prefab(file.id, expander.get_nodes(), out_prefab, diagnostics);
        }

        return diagnostics.empty();
    }

} // namespace wmoge::scene_tools
