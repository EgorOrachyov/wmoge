// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "bloom_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/bloom_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace bloom_shader = shaders::bloom_cs;

        /** @brief One mip of a texture. */
        struct Image {
            rdg::TextureRef   texture;
            rhi::TextureRange range;
        };

        [[nodiscard]] Image get_mip(rdg::TextureRef texture, u32 mip) noexcept {
            return {.texture = texture, .range = {.base_mip = mip, .mip_count = 1}};
        }

        void add_bloom_pass(
            const FrameBuild&           frame,
            rdg::GraphName              name,
            rhi::ComputePipelineHandle  pipeline,
            const Image&                source,
            const Image&                wider,
            const Image&                output,
            const bloom_shader::Params& params
        ) noexcept {
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    pass.read(source.texture, rhi::ShaderStage::Compute, source.range);
                    pass.read(wider.texture, rhi::ShaderStage::Compute, wider.range);
                    pass.write(output.texture, rhi::ShaderStage::Compute, output.range);
                },
                [=, sampler = frame.system.textures.get_linear_clamp()](rdg::PassContext& context) {
                    const bloom_shader::Set1 resources{
                        .source       = context.get_view(source.texture, source.range),
                        .wider        = context.get_view(wider.texture, wider.range),
                        .linear_clamp = sampler,
                        .output       = context.get_view(output.texture, output.range),
                    };
                    run_image_shader(
                        context,
                        pipeline,
                        {.width = params.size.x, .height = params.size.y},
                        nullptr,
                        resources,
                        params
                    );
                }
            );
        }

    } // namespace

    Status BloomPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(bloom_shader::REDUCE_PASS, m_reduce));
        return pipelines.get(bloom_shader::ENLARGE_PASS, m_enlarge);
    }

    rdg::TextureRef BloomPass::add(
        const FrameBuild&    frame,
        rdg::TextureRef      light,
        const rhi::Extent3D& extent,
        const Bloom&         settings
    ) const noexcept {
        const rdg::TextureRef black = frame.system.textures.get_black();
        if (settings.strength <= 0.0f && settings.dirt_strength <= 0.0f) {
            return black;
        }

        const rhi::Extent3D half{.width = std::max(extent.width / 2, 1u), .height = std::max(extent.height / 2, 1u)};
        const u32           smaller   = std::min(half.width, half.height);
        u32                 mip_count = 1;
        while (mip_count < MIP_COUNT && (smaller >> mip_count) > 1) {
            ++mip_count;
        }

        const auto get_size = [&](u32 mip) {
            return Vec2u(std::max(half.width >> mip, 1u), std::max(half.height >> mip, 1u));
        };
        const rdg::TextureDesc desc{.format = LIGHT_FORMAT, .extent = half, .mip_count = mip_count};
        const rdg::TextureRef  reduced = frame.graph.create_texture("reduced light", desc);
        for (u32 mip = 0; mip < mip_count; ++mip) {
            const Image source = mip == 0 ? Image{.texture = light} : get_mip(reduced, mip - 1);
            add_bloom_pass(
                frame,
                "reduce light",
                m_reduce,
                source,
                {.texture = black},
                get_mip(reduced, mip),
                {.size = get_size(mip), .is_first = mip == 0 ? 1u : 0u}
            );
        }

        if (mip_count == 1) {
            return reduced;
        }

        const rdg::TextureRef bloom =
            frame.graph.create_texture("bloom", {.format = LIGHT_FORMAT, .extent = half, .mip_count = mip_count - 1});
        for (u32 mip = mip_count - 1; mip-- > 0;) {
            add_bloom_pass(
                frame,
                "spread light",
                m_enlarge,
                get_mip(reduced, mip),
                get_mip(mip + 2 == mip_count ? reduced : bloom, mip + 1),
                get_mip(bloom, mip),
                {.size = get_size(mip), .radius = std::clamp(settings.radius, 0.0f, 1.0f)}
            );
        }

        return bloom;
    }

} // namespace wmoge::render::detail
