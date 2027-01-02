// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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

        /** @brief Check a part of the instances. A full round takes several frames. */
        void update(const SceneState& scene, const StreamingView& view) noexcept;

        /** @brief State the wishes of all assets after a full round. */
        void apply(asset::AssetSystem& assets) noexcept;

    private:
        void check_effects(const SceneState& scene, const StreamingView& view) noexcept;
        void check_instance(const SceneState& scene, u32 index, const StreamingView& view) noexcept;

    private:
        RenderSystemState& m_system;
        u32                m_next_instance = 0;
        bool               m_is_complete   = false; ///< A round has ended, and its wishes were not stated yet.
    };

} // namespace wmoge::render::detail
