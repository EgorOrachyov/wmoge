// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/render/texture.generated.hpp>
#include <wmoge/rhi/format.hpp>

namespace wmoge::render {

    [[nodiscard]] WG_ENGINE_API rhi::Format to_rhi_format(TextureFormat format) noexcept;

    /** @brief Largest piece of a texture that is loaded at once. The uploader needs room for it. */
    inline constexpr u64 MAX_TEXTURE_PART_SIZE = 32 * 1024 * 1024;

    /** @brief Return the next multiple of 16, at which a mip can start. */
    [[nodiscard]] constexpr u64 align_mip(u64 offset) noexcept {
        return (offset + 15) & ~u64{15};
    }

    /** @brief Return whether sizes, mips and layers fit together. */
    [[nodiscard]] WG_ENGINE_API bool is_valid_texture(const TextureDesc& desc) noexcept;

    /** @brief Return the bytes of one mip with all its layers, as `Texture` parts and uploads store it. */
    [[nodiscard]] WG_ENGINE_API u64 get_mip_size(const TextureDesc& desc, u32 mip) noexcept;

    /** @brief Return the bytes of several mips. Each one starts at a multiple of 16. */
    [[nodiscard]] WG_ENGINE_API u64 get_mips_size(const TextureDesc& desc, u32 first_mip, u32 end_mip) noexcept;

    /** @brief Image made by code. Everything is copied. */
    struct TextureData {
        TextureDesc      desc;
        Span<const byte> mips; ///< From large to small, each one at a multiple of 16.
    };

} // namespace wmoge::render
