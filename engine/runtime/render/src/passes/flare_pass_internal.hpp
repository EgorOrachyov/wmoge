// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

#include <wmoge/engine/shaders/flares_cs.generated.hpp>

namespace wmoge::render::detail {

    /** @brief Draws the reflections and stars that bright points cause in the lens. */
    class FlarePass {
    public:
        static constexpr u32 MAX_SPARKLES       = 512;  ///< Also in flares_cs.hlsl.
        static constexpr u32 MAX_PLACED_SPRITES = 1024; ///< Elements of all placed flares in the view.

        struct Inputs {
            rdg::TextureRef light; ///< Image without noise, with the size of the view.
            f32             delta_time = 0.0f;
            bool            is_cut     = false;
        };

        explicit FlarePass(RenderSystemState& system) noexcept
            : m_system(system),
              m_visible(system.allocator) {}
        ~FlarePass();

        FlarePass(const FlarePass&)            = delete;
        FlarePass& operator=(const FlarePass&) = delete;

        Status initialize() noexcept;

        /** @brief Return the light of all flares, which tone mapping adds to the image. Black if there are none. */
        [[nodiscard]] Result<rdg::TextureRef>
        add(const FrameBuild& frame, const GBuffer& gbuffer, const Inputs& inputs, const Sparkles& settings) noexcept;

    private:
        struct VisibleFlare {
            u32 index    = 0;
            f32 strength = 0.0f;
        };

        struct PlacedFlares {
            shader::BufferRange sources;
            shader::BufferRange elements;
            u32                 source_count = 0;
            u32                 sprite_count = 0;
        };

        /** @brief Find the flares that shine toward the camera. */
        void select(const FrameBuild& frame) noexcept;
        Status copy_flares(const FrameBuild& frame, PlacedFlares& out) const noexcept;
        [[nodiscard]] rdg::TextureRef
        add_sprite_pass(const FrameBuild& frame, rdg::BufferRef sprites, rdg::BufferRef arguments) const noexcept;

    private:
        RenderSystemState&          m_system;
        rhi::ComputePipelineHandle  m_measure;
        rhi::ComputePipelineHandle  m_select;
        rhi::ComputePipelineHandle  m_place;
        rhi::ComputePipelineHandle  m_finish;
        rhi::GraphicsPipelineHandle m_draw;
        PersistentBuffer            m_visibility; ///< One entry for each flare of a scene.
        Array<VisibleFlare>         m_visible;
        u32                         m_sprite_count = 0; ///< Elements of all visible flares.
    };

} // namespace wmoge::render::detail
