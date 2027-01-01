// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "shadow_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Convert a light to the form for shaders, without a shadow. */
    [[nodiscard]] shaders::scene::Light to_gpu_light(const LightDesc& desc, const Textures& textures) noexcept;

    /** @brief Chooses the lights of a view and finds those that reach each of its cells. */
    class ViewCellsPass {
    public:
        explicit ViewCellsPass(RenderSystemState& system) noexcept
            : m_system(system) {}
        ~ViewCellsPass();

        ViewCellsPass(const ViewCellsPass&)            = delete;
        ViewCellsPass& operator=(const ViewCellsPass&) = delete;

        Status initialize() noexcept;

        /** @brief Find the lights in the view, largest on screen first. Drop the smallest ones if there are too many. */
        void select_lights(const FrameBuild& frame) noexcept;
        [[nodiscard]] Span<const VisibleLight> get_lights() const noexcept { return m_lights.as_span(); }

        /** @brief Copy the lights to the GPU and fill the cells. Passes with the result can light surfaces. */
        [[nodiscard]] Result<LightInputs>
        add(const FrameBuild& frame, const ShadowPass& shadows, bool uses_taa) noexcept;

    private:
        Status
        copy_lights(const FrameBuild& frame, const ShadowPass& shadows, bool uses_taa, LightInputs& out) noexcept;
        void add_cells_pass(const FrameBuild& frame) const noexcept;

    private:
        RenderSystemState&                           m_system;
        rhi::ComputePipelineHandle                   m_pipeline;
        PersistentBuffer                             m_cells;
        FixedArray<VisibleLight, MAX_VISIBLE_LIGHTS> m_lights;
        u32                                          m_shining_count = 0; ///< Without those that wait for a shadow.
        bool                                         m_has_dropped   = false;
    };

} // namespace wmoge::render::detail
