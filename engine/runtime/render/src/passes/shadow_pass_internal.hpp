// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "shadow_views_internal.hpp"
#include "visibility_pass_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>

namespace wmoge::render::detail {

    /** @brief Point or spot light in the view. */
    struct VisibleLight {
        u32 light = 0;    ///< In `SceneLights`.
        f32 size  = 0.0f; ///< Range on screen in parts of the image height.
    };

    /** @brief Draws the shadows that have changed: tiles of point and spot lights, and cascades around the camera. */
    class ShadowPass {
    public:
        static constexpr u32 CASCADE_COUNT = 4;
        static constexpr u32 CASCADE_SIZE  = 2048;
        static constexpr u32 CASCADES_SIZE = 2 * CASCADE_SIZE; ///< All cascades share one texture.

        explicit ShadowPass(RenderSystemState& system) noexcept
            : m_system(system) {}
        ~ShadowPass();

        ShadowPass(const ShadowPass&)            = delete;
        ShadowPass& operator=(const ShadowPass&) = delete;

        Status initialize() noexcept;

        [[nodiscard]] static bool are_enabled() noexcept;

        /** @brief Choose what this frame draws, so that objects can be selected. */
        Status prepare(const FrameBuild& frame, Span<const VisibleLight> lights, bool is_cut) noexcept;
        [[nodiscard]] Span<const ShadowView> get_views() const noexcept { return m_views.as_span(); }

        /** @brief Add the passes that draw. */
        Status add(const FrameBuild& frame, const VisibilityResult& visible) noexcept;

        /** @brief Cascades that can be read, from near to far. */
        struct Cascade {
            ShadowView view;
            Sphere     bounds; ///< Inside which shadows are complete.
            AtlasTile  tile;
        };

        [[nodiscard]] Span<const Cascade> get_cascades() const noexcept { return {m_cascades, m_cascade_count}; }
        [[nodiscard]] const ShadowTexture& get_cascade_texture() const noexcept { return m_cascade_texture; }

    private:
        enum class Target : u8 {
            Static,
            Final,
            Cascades,
        };

        struct Draw {
            AtlasTile tile;
            u32       view   = 0;
            Target    target = Target::Final;
            bool      clears = false;
        };

        static constexpr usize MAX_TILES = 64;
        static constexpr usize MAX_VIEWS = 2 * MAX_TILES + CASCADE_COUNT;

        Status prepare_cascades(const FrameBuild& frame, bool is_cut) noexcept;
        Status prepare_lights(const FrameBuild& frame, Span<const VisibleLight> lights) noexcept;
        void add_view(const ShadowView& view, const AtlasTile& tile, Target target, bool clears) noexcept;
        void add_draws(
            const FrameBuild&          frame,
            rdg::GraphName             name,
            Target                     target,
            rdg::TextureRef            texture,
            const VisibilityResult&    visible,
            const shader::BufferRange& views
        ) const noexcept;

    private:
        RenderSystemState&                m_system;
        rhi::GraphicsPipelineHandle       m_clear;
        ShadowTexture                     m_cascade_texture;
        Cascade                           m_cascades[CASCADE_COUNT];
        u32                               m_cascade_count = 0;
        bool                              m_has_cascades  = false; ///< From an earlier frame.
        FixedArray<ShadowView, MAX_VIEWS> m_views;
        FixedArray<Draw, MAX_VIEWS>       m_draws;
        FixedArray<AtlasTile, MAX_TILES>  m_copies; ///< From the static to the final atlas.
    };

} // namespace wmoge::render::detail
