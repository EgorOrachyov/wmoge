// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Instanced draw of one group, or of one transparent submesh. */
    struct DrawCommand {
        Handle<Material> material;
        bool             is_mirrored    = false;
        u32              first_index    = 0;
        u32              index_count    = 0;
        u32              first_item     = 0; ///< In the list of items.
        u32              instance_count = 0;
    };

    /** @brief Draws of a view from the CPU, or from buffers that the GPU has written. */
    struct ViewDraws {
        // From the CPU. With `arguments`, these only name the materials of the entries.
        Span<const DrawCommand> commands;
        shader::BufferRange     items; ///< `DrawItem` of all commands.

        // From the GPU. Each batch has its own number of commands.
        Span<const DrawBatch> batches;
        rdg::BufferRef        item_buffer;
        rdg::BufferRef        arguments;
        rdg::BufferRef        command_counts;
        u32                   first_command = 0; ///< Of this view.
        u32                   first_count   = 0;

        [[nodiscard]] bool is_empty() const noexcept { return commands.empty() && batches.empty(); }

        /** @brief Declare the reads of a pass that records these draws. */
        void read(rdg::PassBuilder& pass) const;
    };

    /** @brief Visible instances of one view, selected on the CPU. Reference for culling on the GPU. */
    class DrawLists {
    public:
        explicit DrawLists(Allocator& allocator) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;

        enum class Selection : u8 {
            All,
            Transparent, ///< The GPU selects the others.
        };

        /** @brief Select the instances that the view can see. The results are valid until the next call. */
        Status update(const FrameBuild& frame, Selection selection) noexcept;

        /** @brief Opaque and cutout draws, sorted by pipeline. */
        [[nodiscard]] ViewDraws get_opaque() const noexcept {
            return {.commands = m_opaque.as_span(), .items = m_items};
        }

        /** @brief Transparent draws from back to front. */
        [[nodiscard]] ViewDraws get_transparent() const noexcept {
            return {.commands = m_transparent.as_span(), .items = m_items};
        }

        /** @brief Tell whether the list of visible draws on the GPU was full. */
        void report_full(bool is_full) noexcept;

        [[nodiscard]] u32 get_visible_count() const noexcept { return static_cast<u32>(m_visible.size()); }
        [[nodiscard]] u64 count_triangles() const noexcept;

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

        void find_visible(const FrameBuild& frame, Selection selection) noexcept;

        /** @brief Return false if the list is full. */
        bool select(const FrameBuild& frame, u32 instance, Selection selection) noexcept;
        void add_transparent(const FrameBuild& frame, u32 instance, u32 group, f32 distance) noexcept;
        void report_missing(StringView setting) noexcept;

    private:
        Array<VisibleInstance> m_visible;
        Array<u32>             m_counts; ///< Items per group, then the position of its next item.
        Array<TransparentDraw> m_sorted;
        Array<DrawCommand>     m_opaque;
        Array<DrawCommand>     m_transparent;
        shader::BufferRange    m_items;
        u32                    m_max_items    = 0;
        u32                    m_item_count   = 0;
        bool                   m_was_full     = false; ///< Report a full list once until it has space again.
        bool                   m_is_full      = false;
        bool                   m_was_gpu_full = false;
    };

    enum class DrawPass : u8 {
        Depth,
        GBuffer,
        Forward,
        Transparent,
    };

    /**
     * @brief Record draws with the pipelines of one pass. The pass declares them with `ViewDraws::read`.
     * @param indirect Used by passes that light surfaces, which also have to declare it.
     * @param fog The same, but only for transparent ones.
     */
    void record_draws(
        rdg::PassContext&           context,
        const RenderSystemState&    system,
        const ViewDraws&            draws,
        DrawPass                    pass,
        const shaders::scene::Set1& common,
        const IndirectSet&          indirect,
        const FogSet&               fog
    ) noexcept;

    /** @brief Record all draws with one pipeline that declares the bindings of a material pass. */
    void record_draws(
        rdg::PassContext&           context,
        const RenderSystemState&    system,
        const ViewDraws&            draws,
        rhi::GraphicsPipelineHandle pipeline,
        const shaders::scene::Set1& common
    ) noexcept;

    /** @brief Record draws into a shadow. `view` selects one of the matrices in `views`. */
    void record_shadow_draws(
        rdg::PassContext&           context,
        const RenderSystemState&    system,
        const ViewDraws&            draws,
        const shader::BufferRange&  views,
        u32                         view,
        const shaders::scene::Set1& common
    ) noexcept;

    /** @brief Add a pass that draws a view. The function declares the targets. */
    template<typename Function>
    void add_draw_pass(
        const FrameBuild& frame,
        rdg::GraphName    name,
        const ViewDraws&  draws,
        DrawPass          draw_pass,
        Function&&        declare_targets
    ) noexcept {
        const IndirectSet indirect = frame.get_indirect_set();
        const FogSet      fog      = frame.get_fog_set();
        const bool        is_lit   = draw_pass == DrawPass::Forward || draw_pass == DrawPass::Transparent;
        frame.graph.add_pass(
            name,
            [&](rdg::PassBuilder& pass) {
                declare_targets(pass);
                if (is_lit) {
                    indirect.read(pass, rhi::ShaderStage::Pixel);
                    fog.read(pass, rhi::ShaderStage::Pixel);
                }

                draws.read(pass);
                pass.read_index(frame.system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [&system = frame.system, draws, draw_pass, indirect, fog, common = frame.get_common_set()](
                rdg::PassContext& context
            ) { record_draws(context, system, draws, draw_pass, common, indirect, fog); }
        );
    }

    /**
     * @brief Blend transparent objects over the light. Adds no pass if there are none.
     * @return Opacity of the objects for each pixel.
     */
    rdg::TextureRef add_transparent_pass(
        const FrameBuild& frame,
        const ViewDraws&  draws,
        rdg::TextureRef   depth,
        rdg::TextureRef   light
    ) noexcept;

} // namespace wmoge::render::detail
