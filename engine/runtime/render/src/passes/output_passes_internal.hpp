// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "exposure_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Applies the effects of a lens and turns HDR light into the colors of a display, encoded as sRGB. */
    class TonemapPass {
    public:
        explicit TonemapPass(rhi::Device& device) noexcept
            : m_device(device) {}
        ~TonemapPass();

        TonemapPass(const TonemapPass&)            = delete;
        TonemapPass& operator=(const TonemapPass&) = delete;

        Status initialize(PipelineCache& pipelines) noexcept;

        /** @brief Return an image with the size of the output. Scales the light if necessary. */
        [[nodiscard]] rdg::TextureRef
        add(const FrameBuild&          frame,
            rdg::TextureRef            light,
            rdg::TextureRef            bloom,
            rdg::TextureRef            flares,
            const ExposureResult&      exposure,
            const PostProcessSettings& settings,
            const ColorTableBlend&     table_blend) noexcept;

    private:
        /** @brief Everything that the color table depends on. */
        struct TableKey {
            ToneCurve curve        = ToneCurve::AgX;
            f32       contrast     = 0.0f;
            f32       saturation   = 0.0f;
            u32       color_table  = 0; ///< Index for shaders, which changes when the texture is loaded.
            u32       other_table  = 0;
            f32       other_weight = 0.0f;

            bool operator==(const TableKey&) const noexcept = default;
        };

        /** @brief Return the table, and calculate it again after a change. */
        [[nodiscard]] rdg::TextureRef
        add_color_table(const FrameBuild& frame, const ToneMapping& settings, const ColorTableBlend& blend) noexcept;

    private:
        rhi::Device&               m_device;
        rhi::ComputePipelineHandle m_tonemap;
        rhi::ComputePipelineHandle m_color_lut;
        rhi::TextureHandle         m_table;
        TableKey                   m_key;
        bool                       m_has_table = false;
    };

    /** @brief Draws the finished image into the target, which may not allow writes from compute shaders. */
    class CopyPass {
    public:
        /** @brief Create the pipeline for a format of the target. */
        Status set_format(PipelineCache& pipelines, rhi::Format format) noexcept;
        void add(const FrameBuild& frame, rdg::TextureRef color, rdg::TextureRef target) const noexcept;

    private:
        rhi::GraphicsPipelineHandle m_pipeline;
        bool                        m_is_srgb = false;
    };

} // namespace wmoge::render::detail
