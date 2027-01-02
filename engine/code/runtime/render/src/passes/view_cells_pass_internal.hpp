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

    /** @brief Largest numbers of baked boxes in one view. */
    inline constexpr u32 MAX_VISIBLE_VOLUMES           = 64;
    inline constexpr u32 MAX_VISIBLE_REFLECTION_PROBES = 64;

    /** @brief Everything that the cells refer to. */
    struct CellInputs {
        LightInputs    lights;
        IndirectInputs indirect;
    };

    /** @brief Chooses the lights and baked boxes of a view and finds those that reach each of its cells. */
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

        /** @brief Copy everything to the GPU and fill the cells. Passes with the result can light surfaces. */
        [[nodiscard]] Result<CellInputs>
        add(const FrameBuild& frame, const ShadowPass& shadows, bool uses_taa) noexcept;

    private:
        /** @brief Selected entry of a list in the scene. */
        struct VisibleBox {
            u32 index    = 0;
            i32 priority = 0;
            f32 radius   = 0.0f;
        };

        using VisibleVolumes = FixedArray<VisibleBox, MAX_VISIBLE_VOLUMES>;
        static_assert(MAX_VISIBLE_VOLUMES == MAX_VISIBLE_REFLECTION_PROBES);

        /** @brief Find the boxes in the view, the most important one first. */
        template<typename Record>
        [[nodiscard]] static VisibleVolumes
        select_boxes(const FrameBuild& frame, Span<const Record> records, bool& has_dropped) noexcept;

        Status copy_boxes(const FrameBuild& frame, IndirectInputs& out) noexcept;
        Status
        copy_lights(const FrameBuild& frame, const ShadowPass& shadows, bool uses_taa, LightInputs& out) noexcept;
        void add_cells_pass(const FrameBuild& frame) const noexcept;

    private:
        RenderSystemState&                           m_system;
        rhi::ComputePipelineHandle                   m_pipeline;
        PersistentBuffer                             m_cells;
        FixedArray<VisibleLight, MAX_VISIBLE_LIGHTS> m_lights;
        u32                                          m_shining_count     = 0; ///< Without those that wait for a shadow.
        u32                                          m_volume_count      = 0;
        u32                                          m_reflection_count  = 0;
        bool                                         m_has_dropped       = false;
        bool                                         m_has_dropped_boxes = false;
    };

} // namespace wmoge::render::detail
