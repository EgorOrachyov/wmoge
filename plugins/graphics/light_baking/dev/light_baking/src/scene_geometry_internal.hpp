// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "bvh_internal.hpp"

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/scene_tools/light_bake_source.generated.hpp>

#include <vector>

namespace wmoge::light_baking::detail {

    /** @brief Triangles of all static objects in world space. Their tiles are indices of materials. */
    struct SceneGeometry {
        std::vector<BvhTriangle>    triangles{};
        std::vector<asset::AssetId> materials{}; ///< Material instances without repetition.
    };

    /** @brief Read the meshes of a scene. Return false after reporting a failure. */
    [[nodiscard]] bool collect_geometry(
        const scene_tools::LightBakeSceneSource& scene,
        cooking::CookContext&                    context,
        SceneGeometry&                           out_geometry
    );

    /** @brief Return the lights for the shaders. Those whose direct light is baked come first. */
    [[nodiscard]] std::vector<shaders::trace::BakeLight>
    collect_lights(const scene_tools::LightBakeSceneSource& scene, u32& out_full_light_count);

} // namespace wmoge::light_baking::detail
