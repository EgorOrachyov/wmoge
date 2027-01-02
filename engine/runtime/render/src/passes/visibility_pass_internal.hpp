// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "depth_pyramid_pass_internal.hpp"
#include "draw_lists_internal.hpp"
#include "shadow_views_internal.hpp"

namespace wmoge::render::detail {

    /** @brief What a view draws. */
    struct VisibilityResult {
        ViewDraws       opaque;
        ViewDraws       transparent; ///< Before `hide_transparent`.
        rdg::TextureRef depth;       ///< Depth of the occluders. Null if the G-buffer starts empty.
        ViewDraws       lists;       ///< From the GPU for the camera and all shadows.
        u32             group_count = 0;

        /** @brief Return the draws of one of the shadows that `VisibilityPass::add` received. */
        [[nodiscard]] ViewDraws get_shadow_draws(u32 shadow) const noexcept {
            ViewDraws result     = lists;
            result.first_command = (shadow + 1) * group_count;
            result.first_count   = (shadow + 1) * static_cast<u32>(lists.batches.size());
            return result;
        }
    };

    /**
     * @brief Selects the visible instances of the main view and the objects of changed shadows on the GPU.
     *
     * Large objects that were visible in the last frame are drawn first. Everything behind them is hidden.
     */
    class VisibilityPass {
    public:
        explicit VisibilityPass(RenderSystemState& system) noexcept;
        ~VisibilityPass();

        VisibilityPass(const VisibilityPass&)            = delete;
        VisibilityPass& operator=(const VisibilityPass&) = delete;

        Status initialize() noexcept;

        /** @brief Add the passes of the view and the shadows. After a cut, all large objects are occluders. */
        Status
        add(const FrameBuild&      frame,
            bool                   is_cut,
            Span<const ShadowView> shadows,
            VisibilityResult&      out_result) noexcept;

        /** @brief Empty the draws of transparent objects behind the finished depth. */
        [[nodiscard]] ViewDraws
        hide_transparent(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef depth) noexcept;

        /** @brief Return the pyramid of the finished depth, which all effects of a frame share. */
        [[nodiscard]] rdg::TextureRef get_pyramid(const FrameBuild& frame, rdg::TextureRef depth) noexcept;

        /** @brief Depth pyramid of the occluders in the current frame. Null while the CPU culls. */
        [[nodiscard]] rdg::TextureRef get_occluders() const noexcept { return m_occluder_pyramid; }

    private:
        /** @brief Resources of one frame that several passes use. */
        struct Lists {
            u32            view_count  = 0;
            u32            group_count = 0; ///< Opaque groups of one view.
            u32            batch_count = 0; ///< Of one view.
            rdg::BufferRef group_counts;
            rdg::BufferRef visible;
            rdg::BufferRef counters;
            rdg::BufferRef block_starts;
            rdg::BufferRef starts;
            rdg::BufferRef dispatch_arguments;
            rdg::BufferRef items;
            rdg::BufferRef commands;
            rdg::BufferRef command_counts;
        };

        [[nodiscard]] rdg::TextureRef add_occluders(const FrameBuild& frame, bool is_cut) const noexcept;
        void add_culling(const FrameBuild& frame, rdg::TextureRef pyramid, const Lists& lists) const noexcept;
        void add_list_passes(const FrameBuild& frame, const Lists& lists) const noexcept;
#if WG_ENABLE_NON_RETAIL
        void add_readback(const FrameBuild& frame, const Lists& lists) noexcept;
        void use_cpu_lists(VisibilityResult& result) noexcept;
#endif

    private:
        RenderSystemState&         m_system;
        DrawLists                  m_lists;
        DepthPyramidPass           m_pyramid;
        PersistentBuffer           m_visibility; ///< One bit per instance from the last frame.
        rhi::ComputePipelineHandle m_select_occluders;
        rhi::ComputePipelineHandle m_cull;
        rhi::ComputePipelineHandle m_cull_transparent;
        rhi::ComputePipelineHandle m_sum_blocks;
        rhi::ComputePipelineHandle m_sum_all;
        rhi::ComputePipelineHandle m_place;
        rhi::ComputePipelineHandle m_write_commands;
        rhi::ComputePipelineHandle m_write_items;
        shader::BufferRange        m_cull_views; ///< The camera, then the shadows.
        rdg::TextureRef            m_occluder_pyramid;
        rdg::TextureRef            m_finished_pyramid; ///< Null until an effect needs it.
        bool                       m_is_valid = false; ///< The visibility of the last frame exists.

#if WG_ENABLE_NON_RETAIL
        static constexpr u32 READBACK_FRAMES = 4; ///< More than any device keeps in flight.

        rhi::BufferHandle m_readback; ///< Counters of the last frames.
        u32               m_readback_count = 0;
        ViewState         m_frozen_view;
        bool              m_is_frozen = false;
#endif
    };

} // namespace wmoge::render::detail
