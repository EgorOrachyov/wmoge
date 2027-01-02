// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/fsr/fsr_upscaler.hpp>
#include <wmoge/fsr/shaders/fsr.generated.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::fsr {

    /** @brief A texture of the last image and the same one of the current image. */
    class TexturePair {
    public:
        Status create(rhi::Device& device, StringView name, rhi::Format format, const rhi::Extent3D& extent) noexcept;
        void destroy(rhi::Device& device) noexcept;

        /** @brief Add the textures to the graph. The old one stays null without a history. */
        void import(rdg::RenderGraph& graph, StringView name, u32 index, bool has_history) noexcept;

        rdg::TextureRef old_ref;
        rdg::TextureRef new_ref;

    private:
        rhi::TextureHandle m_textures[2];
    };

    /**
     * @brief Passes of AMD FSR 3.1 in the render graph of the engine.
     * Without the calculation of an exposure, which the image already contains.
     */
    class FsrUpscaler final : public render::Upscaler {
    public:
        explicit FsrUpscaler(rhi::Device& device) noexcept
            : m_device(device) {}
        ~FsrUpscaler() override;

        Status initialize(Span<const byte> shaders) noexcept;

        [[nodiscard]] Result<rdg::TextureRef> add(const render::UpscalerInputs& inputs) noexcept override;

    private:
        struct Pipelines {
            rhi::ComputePipelineHandle clear;
            rhi::ComputePipelineHandle prepare;
            rhi::ComputePipelineHandle changes;
            rhi::ComputePipelineHandle shading;
            rhi::ComputePipelineHandle reactivity;
            rhi::ComputePipelineHandle flicker;
            rhi::ComputePipelineHandle combine;
            rhi::ComputePipelineHandle sharpen;
        };

        struct ChangesImages {
            rdg::TextureRef brightness;
            rdg::TextureRef old_brightness; ///< The same as `brightness` without a history.
            rdg::TextureRef near_motion;
            rdg::TextureRef far_distance;
            rdg::BufferRef  exposure_change;
            rdg::TextureRef half_far_distance;
            rdg::TextureRef changes;
        };

        void add_changes_pass(
            rdg::RenderGraph&              graph,
            const rhi::Extent3D&           extent,
            const shaders::fsr::FsrParams& params,
            const ChangesImages&           images
        ) const noexcept;
        Status create_textures(const rhi::Extent3D& extent, const rhi::Extent3D& output_extent) noexcept;
        void destroy_textures() noexcept;

    private:
        rhi::Device&       m_device;
        Pipelines          m_pipelines;
        rhi::SamplerHandle m_linear_clamp;
        rhi::Extent3D      m_extent;
        rhi::Extent3D      m_output_extent;
        TexturePair        m_accumulation; ///< Number of images that each pixel contains.
        TexturePair        m_brightness;
        TexturePair        m_flicker_history;
        TexturePair        m_image; ///< The result with the strength of thin lines as alpha.
        Vec2               m_jitter;
        u32                m_index       = 0; ///< Texture of each pair to write.
        bool               m_has_history = false;
    };

} // namespace wmoge::fsr
