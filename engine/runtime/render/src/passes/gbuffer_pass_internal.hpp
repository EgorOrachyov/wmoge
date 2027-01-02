// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "draw_lists_internal.hpp"
#include "frame_build_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Surfaces of all visible opaque objects. */
    struct GBuffer {
        static constexpr rhi::Format COLOR_FORMATS[] = {
            rhi::Format::Rgba8UnormSrgb, ///< Base color, occlusion.
            rhi::Format::Rgb10A2Unorm,   ///< Normal.
            rhi::Format::Rgba8Unorm,     ///< Roughness, metallic, specular, custom.
            rhi::Format::Rg16Float,      ///< Motion since the last image, in parts of its size.
            rhi::Format::Rg11B10Float,   ///< Emission with exposure.
            rhi::Format::R32Uint,        ///< Instance, shading model, flags, custom.
        };

        rdg::TextureRef color;
        rdg::TextureRef normal;
        rdg::TextureRef surface;
        rdg::TextureRef motion;
        rdg::TextureRef light;
        rdg::TextureRef object;
        rdg::TextureRef depth;

        /** @brief Declare the reads of everything except the motion. */
        void read(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const;
    };

    /** @brief Draws opaque and cutout objects with the pipelines of their materials. */
    struct GBufferPass {
        /** @param occluder_depth Depth of some of the same objects, or null to start empty. */
        [[nodiscard]] GBuffer
        add(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef occluder_depth) const noexcept;
    };

} // namespace wmoge::render::detail
