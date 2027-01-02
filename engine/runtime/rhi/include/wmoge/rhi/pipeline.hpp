// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/flags.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>

namespace wmoge::rhi {

    struct ComputePipeline;
    struct GraphicsPipeline;

    using ComputePipelineHandle  = Handle<ComputePipeline>;
    using GraphicsPipelineHandle = Handle<GraphicsPipeline>;

    inline constexpr u32 MAX_COLOR_TARGETS = 8;

    enum class Topology : u8 {
        TriangleList,
        TriangleStrip,
        LineList,
        LineStrip,
        PointList,
    };

    enum class FillMode : u8 {
        Solid,
        Wireframe,
    };

    /** @brief Front faces wind counterclockwise. */
    enum class CullMode : u8 {
        None,
        Front,
        Back,
    };

    enum class BlendFactor : u8 {
        Zero,
        One,
        SourceColor,
        OneMinusSourceColor,
        SourceAlpha,
        OneMinusSourceAlpha,
        DestinationColor,
        OneMinusDestinationColor,
        DestinationAlpha,
        OneMinusDestinationAlpha,
    };

    enum class BlendOp : u8 {
        Add,
        Subtract,
        ReverseSubtract,
        Min,
        Max,
    };

    enum class ColorMask : u8 {
        Red   = 1 << 0,
        Green = 1 << 1,
        Blue  = 1 << 2,
        Alpha = 1 << 3,
        All   = Red | Green | Blue | Alpha,
    };

    [[nodiscard]] constexpr Flags<ColorMask> operator|(ColorMask lhs, ColorMask rhs) noexcept {
        return Flags<ColorMask>(lhs) | rhs;
    }

    /** @brief Disabled by default. The factors then have no effect. */
    struct BlendState {
        bool        is_enabled        = false;
        BlendFactor source_color      = BlendFactor::One;
        BlendFactor destination_color = BlendFactor::Zero;
        BlendOp     color_op          = BlendOp::Add;
        BlendFactor source_alpha      = BlendFactor::One;
        BlendFactor destination_alpha = BlendFactor::Zero;
        BlendOp     alpha_op          = BlendOp::Add;
    };

    struct ColorTargetDesc {
        Format           format = Format::Undefined;
        BlendState       blend;
        Flags<ColorMask> write_mask = ColorMask::All;
    };

    struct DepthBias {
        f32 constant = 0.0f;
        f32 slope    = 0.0f;
        f32 clamp    = 0.0f;
    };

    enum class StencilOp : u8 {
        Keep,
        Zero,
        Replace,
        IncrementAndClamp,
        DecrementAndClamp,
        Invert,
        IncrementAndWrap,
        DecrementAndWrap,
    };

    struct StencilFaceState {
        StencilOp fail       = StencilOp::Keep;
        StencilOp depth_fail = StencilOp::Keep;
        StencilOp pass       = StencilOp::Keep;
        CompareOp compare    = CompareOp::Always;
    };

    /** @brief Depth is reversed, so nearer surfaces have greater values. */
    struct DepthStencilState {
        bool             tests_depth   = false;
        bool             writes_depth  = false;
        CompareOp        depth_compare = CompareOp::GreaterOrEqual;
        bool             tests_stencil = false;
        StencilFaceState front;
        StencilFaceState back;
        u8               stencil_read_mask  = 0xFF;
        u8               stencil_write_mask = 0xFF;
        u8               stencil_reference  = 0;
    };

    /**
     * @brief Complete state apart from the viewport and scissor. Set either a vertex or a mesh shader.
     * Vertex shaders fetch their own vertices.
     */
    struct GraphicsPipelineDesc {
        DebugName                   name;
        ShaderHandle                vertex_shader;
        ShaderHandle                mesh_shader;  ///< Generates primitives without an index buffer.
        ShaderHandle                pixel_shader; ///< Null for passes that write only depth.
        Span<const ColorTargetDesc> color_targets;
        Format                      depth_format = Format::Undefined;      ///< Undefined without a depth target.
        Topology                    topology     = Topology::TriangleList; ///< Ignored with a mesh shader.
        FillMode                    fill_mode    = FillMode::Solid;
        CullMode                    cull_mode    = CullMode::Back;
        DepthBias                   depth_bias;
        DepthStencilState           depth_stencil;
    };

    struct ComputePipelineDesc {
        DebugName    name;
        ShaderHandle shader;
    };

} // namespace wmoge::rhi
