// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/format.hpp>

namespace wmoge::rhi {

    FormatInfo get_format_info(Format format) noexcept {
        switch (format) {
            case Format::R8Unorm:
            case Format::R8Uint:
                return {.block_size = 1};
            case Format::Rg8Unorm:
            case Format::R16Unorm:
            case Format::R16Uint:
            case Format::R16Float:
                return {.block_size = 2};
            case Format::Rgba8Unorm:
            case Format::Rgba8Uint:
            case Format::Bgra8Unorm:
            case Format::Rgb10A2Unorm:
            case Format::Rg11B10Float:
            case Format::Rg16Unorm:
            case Format::Rg16Uint:
            case Format::Rg16Float:
            case Format::R32Uint:
            case Format::R32Float:
                return {.block_size = 4};
            case Format::Rgba8UnormSrgb:
            case Format::Bgra8UnormSrgb:
                return {.block_size = 4, .is_srgb = true};
            case Format::Rgba16Unorm:
            case Format::Rgba16Uint:
            case Format::Rgba16Float:
            case Format::Rg32Uint:
            case Format::Rg32Float:
                return {.block_size = 8};
            case Format::Rgba32Uint:
            case Format::Rgba32Float:
                return {.block_size = 16};
            case Format::D16Unorm:
                return {.block_size = 2, .has_depth = true};
            case Format::D32Float:
                return {.block_size = 4, .has_depth = true};
            case Format::D32FloatS8Uint:
                return {.block_size = 8, .has_depth = true, .has_stencil = true};
            case Format::Bc1Unorm:
            case Format::Bc4Unorm:
                return {.block_size = 8, .block_extent = 4};
            case Format::Bc1UnormSrgb:
                return {.block_size = 8, .block_extent = 4, .is_srgb = true};
            case Format::Bc3Unorm:
            case Format::Bc5Unorm:
            case Format::Bc6hUfloat:
            case Format::Bc7Unorm:
                return {.block_size = 16, .block_extent = 4};
            case Format::Bc3UnormSrgb:
            case Format::Bc7UnormSrgb:
                return {.block_size = 16, .block_extent = 4, .is_srgb = true};
            case Format::Undefined:
            case Format::Count:
                break;
        }

        return {};
    }

    u64 get_region_size(Format format, u32 width, u32 height, u32 depth) noexcept {
        const FormatInfo info    = get_format_info(format);
        const u64        columns = (static_cast<u64>(width) + info.block_extent - 1) / info.block_extent;
        const u64        rows    = (static_cast<u64>(height) + info.block_extent - 1) / info.block_extent;
        return columns * rows * depth * info.block_size;
    }

} // namespace wmoge::rhi
