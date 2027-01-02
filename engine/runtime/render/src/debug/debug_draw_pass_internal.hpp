// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../passes/frame_build_internal.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/render/frame_packet.hpp>

#if WG_ENABLE_NON_RETAIL

namespace wmoge::render::detail {

    struct DebugShapes {
        Span<const debug_draw::DebugLine>  lines;
        Span<const debug_draw::DebugShape> shapes;
        Span<const debug_draw::DebugText>  texts;
    };

    [[nodiscard]] inline DebugShapes get_debug_shapes(const FramePacket& packet) noexcept {
        return {
            .lines  = packet.get_debug_lines(),
            .shapes = packet.get_debug_shapes(),
            .texts  = packet.get_debug_texts()
        };
    }

    /** @brief Draws debug shapes over the finished image. Every renderer owns one. */
    class DebugDrawPass {
    public:
        explicit DebugDrawPass(RenderSystemState& system) noexcept
            : m_system(system) {}

        DebugDrawPass(const DebugDrawPass&)            = delete;
        DebugDrawPass& operator=(const DebugDrawPass&) = delete;

        /** @brief Create the pipelines for a format of the target. */
        Status set_format(rhi::Format format) noexcept;

        struct Target {
            rdg::TextureRef texture;
            u32             width  = 0;
            u32             height = 0;
            rhi::Extent3D   depth_extent; ///< Can be smaller than the target.
        };

        /** @brief Add one pass, or none without shapes. A failure is logged once and skips it. */
        void
        add(const FrameBuild&  frame,
            const Camera&      camera,
            const DebugShapes& shapes,
            rdg::TextureRef    depth,
            const Target&      target) noexcept;

    private:
        enum class Pipeline : u8 {
            Surfaces,
            Outlines,
            Lines,
            Letters,
            Count,
        };

        static constexpr usize PIPELINE_COUNT = static_cast<usize>(Pipeline::Count);
        static constexpr usize KIND_COUNT     = static_cast<usize>(debug_draw::ShapeKind::Count);

        struct Draw {
            shader::BufferRange items;
            Pipeline            pipeline       = Pipeline::Lines;
            u32                 vertex_count   = 0;
            u32                 instance_count = 0;
        };

        /** @brief All draws in the order surfaces, lines, text. */
        struct DrawList {
            Draw  draws[2 * KIND_COUNT + 2];
            usize count = 0;
        };

        Status make_draws(const DebugShapes& shapes, DrawList& out_list) const noexcept;
        Status
        add_shapes(Span<const debug_draw::DebugShape> shapes, Pipeline pipeline, DrawList& out_list) const noexcept;
        Status add_lines(Span<const debug_draw::DebugLine> lines, DrawList& out_list) const noexcept;
        Status add_texts(Span<const debug_draw::DebugText> texts, DrawList& out_list) const noexcept;

    private:
        RenderSystemState&          m_system;
        rhi::GraphicsPipelineHandle m_pipelines[PIPELINE_COUNT];
        rhi::Format                 m_format     = rhi::Format::Undefined;
        bool                        m_has_failed = false; ///< Reported already.
    };

} // namespace wmoge::render::detail

#endif
