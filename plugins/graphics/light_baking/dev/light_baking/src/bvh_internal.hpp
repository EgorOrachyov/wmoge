// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/light_baking/shaders/trace.generated.hpp>

#include <vector>

namespace wmoge::light_baking::detail {

    using BvhNode     = shaders::trace::BvhNode;
    using BvhTriangle = shaders::trace::BvhTriangle;

    /** @brief The shader remembers as many nodes, one for each level of the tree. */
    inline constexpr u32 MAX_BVH_DEPTH = 64;

    /**
     * @brief Build a tree of boxes over triangles and sort them in the order of its leaves.
     * The first node is the root. Without triangles, the tree is empty.
     */
    [[nodiscard]] std::vector<BvhNode> build_bvh(std::vector<BvhTriangle>& triangles);

} // namespace wmoge::light_baking::detail
