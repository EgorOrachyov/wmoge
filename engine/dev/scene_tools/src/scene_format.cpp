// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_format_internal.hpp"

#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/yaml/yaml.hpp>

namespace wmoge::scene_tools::detail {

    using namespace reflection;
    using serialization_tools::Diagnostics;
    using serialization_tools::ReadMode;

    namespace {

        void add_node_to_key(KeyBuilder& builder, const yaml::Node& node) {
            builder.add(StringView(node.key));
            builder.add(StringView(node.value));
            builder.add(static_cast<u64>(node.kind) << 1 | (node.quoted ? 1 : 0));
            builder.add(u64{node.children.size()});
            for (const yaml::Node& child : node.children) {
                add_node_to_key(builder, child);
            }
        }

        /** @brief Call a function with the fields of a component. Invalid ones have been reported by the reader. */
        template<typename Function>
        void visit_fields(
            const ComponentRegistry& components,
            StringView               name,
            const yaml::Node&        fields,
            ReadMode                 mode,
            Function&&               function
        ) {
            if (const Description* const type = components.find(name)) {
                const OwnedObject object(*type);
                Diagnostics       ignored;
                if (!read_fields(fields, {}, object.view(), mode, ignored)) {
                    ignored.items.clear();
                }

                function(object.view());
            }
        }

    } // namespace

    void SceneModel::collect_references(std::vector<asset::AssetId>& out_assets) const {
        const auto add_fields = [&](ObjectView object) {
            visit_asset_refs(object, [&](const AssetRefField& field) {
                out_assets.push_back(asset::AssetId(field.asset_id()));
            });
        };
        for (const RegionEntrySource& region : document.scene.regions) {
            out_assets.push_back(asset::AssetId(region.file.uuid()));
        }

        for (const std::vector<SceneNode>* nodes : {&document.nodes, &document.on_demand}) {
            for (const SceneNode& node : *nodes) {
                if (node.prefab()) {
                    out_assets.push_back(node.prefab());
                }

                for (const NodeComponent& component : node.components) {
                    visit_fields(m_components, component.type, *component.fields, ReadMode::Replace, add_fields);
                }

                for (const NodeOverride& item : node.overrides) {
                    visit_fields(m_components, item.target.component, *item.set, ReadMode::Merge, add_fields);
                }
            }
        }
    }

    void SceneModel::add_to_key(KeyBuilder& builder) const {
        // The values contain current defaults, and the layout covers changes of the cooked form.
        const auto add_fields = [&](ObjectView object) {
            builder.add(object.type().cooked().layout);
            builder.add(object);
        };
        SceneFieldsSource  scene  = document.scene;
        RegionFieldsSource region = document.region;
        builder.add(ObjectView(scene));
        builder.add(ObjectView(region));
        for (const std::vector<SceneNode>* nodes : {&document.nodes, &document.on_demand}) {
            builder.add(u64{nodes->size()});
            for (const SceneNode& node : *nodes) {
                NodeFieldsSource fields = node.fields;
                fields.name.clear(); // Only for people.
                builder.add(ObjectView(fields));
                builder.add(u64{node.is_static});
                builder.add(u64{node.components.size()});
                for (const NodeComponent& component : node.components) {
                    builder.add(StringView(component.type));
                    visit_fields(m_components, component.type, *component.fields, ReadMode::Replace, add_fields);
                }

                builder.add(u64{node.overrides.size()});
                for (const NodeOverride& item : node.overrides) {
                    OverrideFieldsSource target = item.target;
                    builder.add(ObjectView(target));
                    // An override can set a default value, which only the text shows.
                    add_node_to_key(builder, *item.set);
                    visit_fields(m_components, item.target.component, *item.set, ReadMode::Merge, add_fields);
                }
            }
        }
    }

    std::unique_ptr<asset_tools::AssetModel>
    SceneFormat::read(const serialization_tools::Document& document, Diagnostics& diagnostics) const {
        auto model = std::make_unique<SceneModel>(m_components);
        if (!read_scene(document, m_kind, m_components, model->document, diagnostics)) {
            WG_VERIFY(!diagnostics.empty());
        }

        return model;
    }

} // namespace wmoge::scene_tools::detail
