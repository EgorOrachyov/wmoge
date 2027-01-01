// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Instanced draw of one group, or of one transparent submesh. */
    struct DrawCommand {
        Handle<Material> material;
        u32              first_index    = 0;
        u32              index_count    = 0;
        u32              first_item     = 0; ///< In the list of items.
        u32              instance_count = 0;
    };

    /** @brief Visible instances of one view, selected on the CPU. Reference for culling on the GPU. */
    class DrawLists {
    public:
        explicit DrawLists(Allocator& allocator) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;

        /** @brief Select the instances that the view can see. The results are valid until the next call. */
        Status update(const FrameBuild& frame) noexcept;

        /** @brief Opaque and cutout draws, sorted by pipeline. */
        [[nodiscard]] Span<const DrawCommand> get_opaque() const noexcept { return m_opaque.as_span(); }

        /** @brief Transparent draws from back to front. */
        [[nodiscard]] Span<const DrawCommand> get_transparent() const noexcept { return m_transparent.as_span(); }

        /** @brief Items of all draws as `DrawItem`. */
        [[nodiscard]] const shader::BufferRange& get_items() const noexcept { return m_items; }

    private:
        struct VisibleInstance {
            u32 instance = 0;
            u32 lod      = 0;
        };

        struct TransparentDraw {
            u32 instance = 0;
            u32 group    = 0;
            u64 sort_key = 0;
        };

        void find_visible(const FrameBuild& frame) noexcept;
        void add_transparent(const FrameBuild& frame, u32 instance, u32 group, f32 distance) noexcept;
        void report_full(StringView setting) noexcept;

    private:
        Array<VisibleInstance> m_visible;
        Array<u32>             m_counts; ///< Items per group, then the position of its next item.
        Array<TransparentDraw> m_sorted;
        Array<DrawCommand>     m_opaque;
        Array<DrawCommand>     m_transparent;
        shader::BufferRange    m_items;
        u32                    m_max_items  = 0;
        u32                    m_item_count = 0;
        bool                   m_was_full   = false; ///< Report a full list once until it has space again.
        bool                   m_is_full    = false;
    };

    enum class DrawPass : u8 {
        Depth,
        Forward,
        Transparent,
    };

    /** @brief Record draws with the pipelines of one pass. Bind nothing else in between. */
    void record_draws(
        rhi::CommandBuffer&         commands,
        const RenderSystemState&    system,
        Span<const DrawCommand>     draws,
        DrawPass                    pass,
        const shaders::scene::Set1& common,
        const shader::BufferRange&  items
    ) noexcept;

} // namespace wmoge::render::detail
