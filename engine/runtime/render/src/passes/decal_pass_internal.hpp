// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Return a sphere around the box of a decal. */
    [[nodiscard]] Sphere get_decal_bounds(const DecalInstanceDesc& decal) noexcept;

    /** @brief Changes the surfaces of the G-buffer below decals. */
    class DecalPass {
    public:
        explicit DecalPass(RenderSystemState& system) noexcept
            : m_system(system),
              m_visible(system.allocator) {}

        Status initialize() noexcept;
        Status add(const FrameBuild& frame, const GBuffer& gbuffer) noexcept;

    private:
        struct VisibleDecal {
            u32 index    = 0;
            i32 priority = 0;
            f32 size     = 0.0f; ///< Part of the image height.
        };

        /** @brief Find the decals to draw, those that cover others last. */
        void select(const FrameBuild& frame) noexcept;

    private:
        RenderSystemState&          m_system;
        rhi::GraphicsPipelineHandle m_pipeline;
        Array<VisibleDecal>         m_visible;
        bool                        m_has_dropped = false;
    };

} // namespace wmoge::render::detail
