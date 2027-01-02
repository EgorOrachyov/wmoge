// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Adds what opaque surfaces mirror: parts of the image where possible, otherwise cubemaps and probe light. */
    class ReflectionsPass {
    public:
        struct Inputs {
            rdg::TextureRef light;
            rdg::TextureRef occlusion;
            rdg::TextureRef pyramid; ///< Of the finished depth. Null without reflections of the image.
        };

        struct Result {
            rdg::TextureRef light;
            rdg::TextureRef image; ///< Reflections of the image at half resolution. Null if they are off.
        };

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return true if the settings ask for reflections of the image. */
        [[nodiscard]] static bool uses_image(const RendererSettings& system, const Reflections& settings) noexcept;

        /**
         * @param uses_taa Change the noise in each frame and combine several ones.
         * @param history Keeps the last reflections of the image.
         */
        [[nodiscard]] wmoge::Result<Result>
        add(const FrameBuild&  frame,
            const GBuffer&     gbuffer,
            const Inputs&      inputs,
            const Reflections& settings,
            bool               uses_taa,
            ViewHistory&       history) const noexcept;

    private:
        [[nodiscard]] rdg::TextureRef add_image_passes(
            const FrameBuild&  frame,
            const GBuffer&     gbuffer,
            const Inputs&      inputs,
            const Reflections& settings,
            bool               uses_taa,
            ViewHistory&       history
        ) const noexcept;

    private:
        rhi::ComputePipelineHandle m_trace;
        rhi::ComputePipelineHandle m_smooth;
        rhi::ComputePipelineHandle m_combine;
    };

} // namespace wmoge::render::detail
