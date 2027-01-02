// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/device.hpp>

#include <vector>

namespace wmoge::light_baking::detail {

    /** @brief How light meets a material instance. */
    struct BakedMaterial {
        bool blocks_light = false; ///< False for transparent materials, which baking ignores.
        bool two_sided    = false;
    };

    /**
     * @brief Square tiles, row by row. Tile i belongs to material i. The left half of the image contains colors with
     * zero alpha in holes, the right half emission in nits.
     */
    struct MaterialImages {
        static constexpr u32 TILE_SIZE = 64; ///< Pixels.

        rhi::TextureHandle         texture;
        u32                        tiles_per_row = 1;
        std::vector<BakedMaterial> materials{};

        [[nodiscard]] u32 get_width() const noexcept { return tiles_per_row * TILE_SIZE; }
    };

    /**
     * @brief Draw each material instance onto a square of one meter.
     * @param shaders Library `engine.wgshaders`.
     * @return False after reporting a failure. The caller owns the texture otherwise.
     */
    [[nodiscard]] bool draw_materials(
        rhi::Device&                       device,
        Span<const byte>                   shaders,
        const std::vector<asset::AssetId>& instances,
        cooking::CookContext&              context,
        MaterialImages&                    out_images
    );

} // namespace wmoge::light_baking::detail
