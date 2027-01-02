// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/scene_tools/scene_document.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/world/scene_data_source.generated.hpp>

#include <functional>
#include <optional>
#include <vector>

namespace wmoge::scene_tools {

    /** @brief File with its identity. The document has no problems of its own. */
    struct SceneFile {
        asset::AssetId       id{};
        StringView           path{}; ///< For messages.
        const SceneDocument* document = nullptr;
    };

    /** @brief Finds a prefab or region. Returns nothing if it does not exist, has problems or has another type. */
    using SceneFileFinder = std::function<std::optional<SceneFile>(asset::AssetId id, SceneFileKind kind)>;

    struct CompilerDesc {
        const ComponentRegistry& components;
        const SceneFileFinder&   find_file;
    };

    /** @brief Return the ID of the prefab that is made from an instance with its overrides. */
    [[nodiscard]] asset::AssetId make_instance_id(asset::AssetId file, u64 node);

    /**
     * @brief Return the roaming and on-demand objects of a file that differ from their prefab.
     * Compile each with `compile_instance` to an own prefab.
     */
    [[nodiscard]] std::vector<const SceneNode*> find_changed_instances(const CompilerDesc& desc, const SceneFile& file);

    /**
     * @brief Turn a file into the data that a world loads.
     *
     * The same file always gives the same data. Each function returns false after reporting all problems. Those inside
     * a nested prefab name its path.
     */
    [[nodiscard]] bool compile_region(
        const CompilerDesc&               desc,
        const SceneFile&                  file,
        world::RegionSource&              out_region,
        serialization_tools::Diagnostics& diagnostics
    );

    /** @brief Compile a scene, and check that every `object` field in it and its regions has a persistent target. */
    [[nodiscard]] bool compile_scene(
        const CompilerDesc&               desc,
        const SceneFile&                  file,
        world::SceneSource&               out_scene,
        serialization_tools::Diagnostics& diagnostics
    );

    /** @brief Compile a prefab for spawning, with its complete hierarchy. */
    [[nodiscard]] bool compile_prefab(
        const CompilerDesc&               desc,
        const SceneFile&                  file,
        world::PrefabSource&              out_prefab,
        serialization_tools::Diagnostics& diagnostics
    );

    /** @brief Compile an instance with its overrides like a prefab. Only the node itself is read from the file. */
    [[nodiscard]] bool compile_instance(
        const CompilerDesc&               desc,
        const SceneFile&                  file,
        const SceneNode&                  node,
        world::PrefabSource&              out_prefab,
        serialization_tools::Diagnostics& diagnostics
    );

} // namespace wmoge::scene_tools
