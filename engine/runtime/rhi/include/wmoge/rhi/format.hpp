// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::rhi {

    /** @brief Texel layouts, with components listed from the lowest address or bit. */
    enum class Format : u8 {
        Undefined,

        R8Unorm,
        R8Uint,
        Rg8Unorm,
        Rgba8Unorm,
        Rgba8UnormSrgb,
        Rgba8Uint,
        Bgra8Unorm,
        Bgra8UnormSrgb,
        Rgb10A2Unorm,
        Rg11B10Float,

        R16Unorm,
        R16Uint,
        R16Float,
        Rg16Unorm,
        Rg16Uint,
        Rg16Float,
        Rgba16Unorm,
        Rgba16Uint,
        Rgba16Float,

        R32Uint,
        R32Float,
        Rg32Uint,
        Rg32Float,
        Rgba32Uint,
        Rgba32Float,

        D16Unorm,
        D32Float,
        D32FloatS8Uint,

        Bc1Unorm,
        Bc1UnormSrgb,
        Bc3Unorm,
        Bc3UnormSrgb,
        Bc4Unorm,
        Bc5Unorm,
        Bc6hUfloat,
        Bc7Unorm,
        Bc7UnormSrgb,

        Count,
    };

    /** @brief Storage and interpretation of a format. */
    struct FormatInfo {
        u8   block_size   = 0; ///< Bytes of one texel or compressed block. Zero for Undefined.
        u8   block_extent = 1; ///< Texels along each side of a block.
        bool has_depth    = false;
        bool has_stencil  = false;
        bool is_srgb      = false;

        [[nodiscard]] constexpr bool is_compressed() const noexcept { return block_extent > 1; }
    };

    enum class IndexFormat : u8 {
        Uint16,
        Uint32,
    };

    [[nodiscard]] WG_ENGINE_API FormatInfo get_format_info(Format format) noexcept;

    [[nodiscard]] constexpr u32 get_index_size(IndexFormat format) noexcept {
        return format == IndexFormat::Uint16 ? 2 : 4;
    }

    /** @brief Bytes of a tightly packed region. The extent is rounded up to whole blocks. */
    [[nodiscard]] WG_ENGINE_API u64 get_region_size(Format format, u32 width, u32 height, u32 depth) noexcept;

} // namespace wmoge::rhi
