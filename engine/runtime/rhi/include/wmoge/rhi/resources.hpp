// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/flags.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>
#include <wmoge/rhi/format.hpp>

#include <algorithm>
#include <type_traits>

namespace wmoge::rhi {

    struct Buffer;
    struct Sampler;
    struct Texture;
    struct TextureView;

    using BufferHandle      = Handle<Buffer>;
    using SamplerHandle     = Handle<Sampler>;
    using TextureHandle     = Handle<Texture>;
    using TextureViewHandle = Handle<TextureView>;

    /** @brief Selects everything from the base to the end. */
    inline constexpr u32 ALL_REMAINING = 0xFFFF'FFFF;

    /** @brief Selects everything from the offset to the end of a buffer. */
    inline constexpr u64 WHOLE_SIZE = 0xFFFF'FFFF'FFFF'FFFF;

    /**
     * @brief Position in one bindless table, with the layout of a 32-bit unsigned integer.
     * Zero selects the fallback. Data that stores an index must not outlive the resource.
     */
    template<typename Tag>
    struct ShaderIndex {
        u32 value = 0;

        constexpr bool operator==(const ShaderIndex&) const noexcept = default;
    };

    using SamplerIndex = ShaderIndex<Sampler>;
    using TextureIndex = ShaderIndex<Texture>;

    static_assert(sizeof(TextureIndex) == 4 && std::is_trivially_copyable_v<TextureIndex>);

    enum class MemoryKind : u8 {
        GpuOnly,  ///< Never accessed by the CPU.
        Upload,   ///< Mapped. Written in order by the CPU and never read by it.
        Readback, ///< Mapped. Written by the GPU and read by the CPU.
        Count,
    };

    enum class BufferUsage : u32 {
        ShaderRead        = 1 << 0,
        ShaderWrite       = 1 << 1,
        Index             = 1 << 2,
        IndirectArguments = 1 << 3, ///< Arguments and draw counts.
        CopySource        = 1 << 4,
        CopyDestination   = 1 << 5, ///< Includes fill_buffer.
    };

    enum class TextureUsage : u32 {
        Sampled         = 1 << 0,
        Writable        = 1 << 1, ///< Unfiltered shader reads and writes.
        RenderTarget    = 1 << 2,
        DepthStencil    = 1 << 3,
        CopySource      = 1 << 4,
        CopyDestination = 1 << 5,
    };

    [[nodiscard]] constexpr Flags<BufferUsage> operator|(BufferUsage lhs, BufferUsage rhs) noexcept {
        return Flags<BufferUsage>(lhs) | rhs;
    }

    [[nodiscard]] constexpr Flags<TextureUsage> operator|(TextureUsage lhs, TextureUsage rhs) noexcept {
        return Flags<TextureUsage>(lhs) | rhs;
    }

    /** @brief Shaders reach buffers only through CommandBuffer::bind_resources. */
    struct BufferDesc {
        DebugName          name;
        u64                size = 0; ///< Bytes.
        Flags<BufferUsage> usage;
        MemoryKind         memory = MemoryKind::GpuOnly;
    };

    enum class TextureType : u8 {
        Texture2D,
        Texture3D,
        Cube, ///< Six layers per cube, ordered +X, -X, +Y, -Y, +Z, -Z.
    };

    struct Extent3D {
        u32 width  = 0;
        u32 height = 0;
        u32 depth  = 1;

        constexpr bool operator==(const Extent3D&) const noexcept = default;
    };

    struct Offset3D {
        u32 x = 0;
        u32 y = 0;
        u32 z = 0;
    };

    [[nodiscard]] constexpr Extent3D get_mip_extent(Extent3D extent, u32 mip) noexcept {
        const auto shrink = [mip](u32 size) { return mip < 32 ? std::max(size >> mip, 1u) : 1u; };
        return {.width = shrink(extent.width), .height = shrink(extent.height), .depth = shrink(extent.depth)};
    }

    /** @brief New textures are in the Undefined state. They always use GpuOnly memory. */
    struct TextureDesc {
        DebugName           name;
        TextureType         type   = TextureType::Texture2D;
        Format              format = Format::Undefined;
        Extent3D            extent;
        u32                 mip_count   = 1;
        u32                 layer_count = 1; ///< One for Texture3D. A multiple of six for Cube.
        Flags<TextureUsage> usage;
    };

    /** @brief Mips and layers of one texture. */
    struct TextureRange {
        u32 base_mip    = 0;
        u32 mip_count   = ALL_REMAINING;
        u32 base_layer  = 0;
        u32 layer_count = ALL_REMAINING;
    };

    /** @brief Additional view. It ends with its texture unless destroyed earlier. */
    struct TextureViewDesc {
        DebugName     name;
        TextureHandle texture;
        TextureType   type = TextureType::Texture2D; ///< A Texture2D view may select faces of a cube.
        TextureRange  range;                         ///< Attachments and writes use the first mip.
    };

    enum class Filter : u8 {
        Nearest,
        Linear,
    };

    enum class AddressMode : u8 {
        Repeat,
        MirroredRepeat,
        ClampToEdge,
        ClampToBorder,
    };

    enum class BorderColor : u8 {
        TransparentBlack,
        OpaqueBlack,
        OpaqueWhite,
    };

    enum class CompareOp : u8 {
        Never,
        Less,
        Equal,
        LessOrEqual,
        Greater,
        NotEqual,
        GreaterOrEqual,
        Always,
    };

    struct SamplerDesc {
        DebugName   name;
        Filter      min_filter      = Filter::Linear;
        Filter      mag_filter      = Filter::Linear;
        Filter      mip_filter      = Filter::Linear;
        AddressMode address_u       = AddressMode::Repeat;
        AddressMode address_v       = AddressMode::Repeat;
        AddressMode address_w       = AddressMode::Repeat;
        f32         mip_bias        = 0.0f;
        f32         min_mip         = 0.0f;
        f32         max_mip         = 1000.0f;
        u32         max_anisotropy  = 1;                 ///< One disables anisotropic filtering.
        CompareOp   compare         = CompareOp::Always; ///< Used if comparison is enabled.
        bool        enables_compare = false;             ///< Compare depth, usually for shadow maps.
        BorderColor border_color    = BorderColor::TransparentBlack;
    };

} // namespace wmoge::rhi
