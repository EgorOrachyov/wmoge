// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "scene_expander_internal.hpp"

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/scene_tools/light_baker.hpp>
#include <wmoge/scene_tools/scene_compiler.hpp>

#include <functional>
#include <string>
#include <vector>

namespace wmoge::scene_tools::detail {

    /**
     * @brief Let the probes of all static nodes refer to their derived assets.
     * Lights that can move are not baked, so they never lose their direct light.
     */
    void set_light_bakes(asset::AssetId file, std::vector<ExpandedNode>& nodes);

    /** @brief Call the function with the name of every light group in use that the scene does not list. */
    void find_unknown_light_groups(
        std::vector<ExpandedNode>&                                          nodes,
        const std::vector<std::string>&                                     groups,
        const std::function<void(const ExpandedNode&, const std::string&)>& report
    );

    /** @brief Log lights that should be baked but belong to nodes that can move. */
    void warn_about_moving_lights(const SceneFile& file, std::vector<ExpandedNode>& nodes);

    /**
     * @brief Declare the baked light of all probes in a scene or region. Return false after reporting problems.
     * @param add_scene Declares a scene file with everything it contains.
     */
    [[nodiscard]] bool declare_light_bakes(
        const CompilerDesc&                        desc,
        const SceneFile&                           file,
        const std::function<bool(asset::AssetId)>& add_scene,
        u64                                        baker_hash,
        cooking::DeclareContext&                   context
    );

} // namespace wmoge::scene_tools::detail
