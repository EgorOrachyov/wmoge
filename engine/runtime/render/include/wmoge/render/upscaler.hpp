// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::render {

    /** @brief One image of the scene and how it differs from the last one. */
    struct UpscalerInputs {
        rdg::RenderGraph& graph;
        rdg::TextureRef   light;                 ///< Linear color with the exposure already applied.
        rdg::TextureRef   depth;                 ///< Near distance divided by the distance.
        rdg::TextureRef   motion;                ///< From a pixel to its previous position in parts of the image.
        rdg::TextureRef   reactive;              ///< Opacity of everything that writes no motion.
        rdg::BufferRef    exposure_change;       ///< One f32: exposure of this image divided by that of the last one.
        rhi::Extent3D     extent;                ///< Pixels of all textures.
        rhi::Extent3D     output_extent;         ///< Never smaller than `extent`.
        Vec2              jitter;                ///< Offset of the camera in pixels of `extent`.
        u32               jitter_count  = 1;     ///< Images until the offsets repeat.
        f32               near_distance = 0.1f;  ///< Meters.
        bool              is_cut        = false; ///< Ignore all earlier images.
    };

    /**
     * @brief Replaces TAA and turns several small images into a large one.
     * Each renderer has its own, because it remembers the last images.
     */
    class Upscaler {
    public:
        WG_ENGINE_API Upscaler() noexcept;
        WG_ENGINE_API virtual ~Upscaler();

        Upscaler(const Upscaler&)            = delete;
        Upscaler& operator=(const Upscaler&) = delete;

        /** @brief Add the passes of one image to the graph and return the large image. */
        [[nodiscard]] virtual Result<rdg::TextureRef> add(const UpscalerInputs& inputs) noexcept = 0;
    };

    struct UpscalerType {
        /** @brief Create an upscaler with memory from the allocator. Its renderer destroys it. */
        using Factory = Result<Upscaler*> (*)(rhi::Device& device, Allocator& allocator, Span<const byte> shaders);

        Factory          create = nullptr;
        Span<const byte> shaders; ///< Library of the upscaler. Borrowed until the render system shuts down.
    };

} // namespace wmoge::render
