// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/render/render_system.hpp>

namespace wmoge::asset {
    class AssetSystem;
} // namespace wmoge::asset

namespace wmoge::render::detail {

    class RenderSystemState;
    class SceneState;

    /** @brief Chooses the levels of meshes and textures from the sizes of their instances on the screen. */
    class Streaming {
    public:
        explicit Streaming(RenderSystemState& system) noexcept
            : m_system(system) {}

        /** @brief Check a part of the instances. After a full round, state the wishes of all assets. */
        void update(asset::AssetSystem& assets, const SceneState& scene, const StreamingView& view) noexcept;

    private:
        void check_instance(const SceneState& scene, u32 index, const StreamingView& view) noexcept;
        void apply(asset::AssetSystem& assets) noexcept;

    private:
        RenderSystemState& m_system;
        u32                m_next_instance = 0;
    };

} // namespace wmoge::render::detail
