// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/scene_tools/scene_file_source.generated.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <memory>
#include <string>
#include <vector>

namespace wmoge::scene_tools {

    enum class SceneFileKind : u8 {
        Scene,
        Region,
        Prefab,
    };

    /** @brief Component of a node as written in the file, so that saving does not change it. */
    struct NodeComponent {
        std::string                       type;
        std::shared_ptr<const yaml::Node> fields;
    };

    /** @brief Values that an instance changes in one component of its prefab. */
    struct NodeOverride {
        OverrideFieldsSource              target;
        std::shared_ptr<const yaml::Node> set;
        u32                               line = 0;
    };

    /** @brief Object in a file. It has either components or a prefab. */
    struct SceneNode {
        NodeFieldsSource           fields;
        bool                       is_static = false;
        std::vector<NodeComponent> components;
        std::vector<NodeOverride>  overrides;
        u32                        line = 0;

        [[nodiscard]] asset::AssetId prefab() const noexcept { return asset::AssetId(fields.prefab.uuid()); }
    };

    /** @brief Editable contents of a `.wgscene`, `.wgregion` or `.wgprefab` file. Fields of other kinds stay empty. */
    struct SceneDocument {
        SceneFileKind          kind = SceneFileKind::Scene;
        SceneFieldsSource      scene;
        RegionFieldsSource     region;
        std::vector<SceneNode> nodes;
        std::vector<SceneNode> on_demand;
    };

    /** @brief Return the schema name of the asset type that a file contains. */
    [[nodiscard]] StringView get_type_name(SceneFileKind kind) noexcept;

    /** @brief Read a file and check everything that does not depend on other files. Return false for any problem. */
    [[nodiscard]] bool read_scene(
        const serialization_tools::Document& file,
        SceneFileKind                        kind,
        const ComponentRegistry&             components,
        SceneDocument&                       out_document,
        serialization_tools::Diagnostics&    diagnostics
    );

    [[nodiscard]] bool write_scene(
        const SceneDocument&              document,
        asset::AssetId                    id,
        serialization_tools::TextFormat   format,
        std::string&                      out_text,
        serialization_tools::Diagnostics& diagnostics
    );

} // namespace wmoge::scene_tools
