// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "depth_pyramid_pass_internal.hpp"

#include <wmoge/engine/shaders/depth_pyramid_cs.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        namespace pyramid_shader = shaders::depth_pyramid_cs;

        constexpr u32 MIPS_PER_PASS = 4;
        constexpr u32 GROUP_SIZE    = 8;

        /** @brief Return half of the size, rounded up so that every mip has exactly half the size of the last one. */
        [[nodiscard]] u32 get_pyramid_size(u32 size) noexcept {
            constexpr u32 UNIT = 1u << (DepthPyramidPass::MIP_COUNT - 1);
            return ((size + 1) / 2 + UNIT - 1) / UNIT * UNIT;
        }

        [[nodiscard]] rhi::TextureRange get_mip(u32 mip) noexcept {
            return {.base_mip = mip, .mip_count = 1};
        }

    } // namespace

    Status DepthPyramidPass::initialize(PipelineCache& pipelines) noexcept {
        return pipelines.get(pyramid_shader::REDUCE_PASS, m_pipeline);
    }

    rdg::TextureRef
    DepthPyramidPass::add(const FrameBuild& frame, rdg::GraphName name, rdg::TextureRef depth) const noexcept {
        const u32             width   = get_pyramid_size(frame.extent.width);
        const u32             height  = get_pyramid_size(frame.extent.height);
        const rdg::TextureRef pyramid = frame.graph.create_texture(
            name,
            {.format = rhi::Format::Rg32Float, .extent = {.width = width, .height = height}, .mip_count = MIP_COUNT}
        );

        static_assert(MIP_COUNT % MIPS_PER_PASS == 0);
        for (u32 mip = 0; mip < MIP_COUNT; mip += MIPS_PER_PASS) {
            const bool                   is_first = mip == 0;
            const pyramid_shader::Params params{
                .source_size = is_first ? Vec2u(frame.extent.width, frame.extent.height)
                                        : Vec2u(width >> (mip - 1), height >> (mip - 1)),
                .is_depth    = is_first ? 1u : 0u,
            };
            const rdg::TextureRef   source       = is_first ? depth : pyramid;
            const rhi::TextureRange source_range = is_first ? rhi::TextureRange() : get_mip(mip - 1);
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    pass.read(source, rhi::ShaderStage::Compute, source_range);
                    for (u32 i = 0; i < MIPS_PER_PASS; ++i) {
                        pass.write(pyramid, rhi::ShaderStage::Compute, get_mip(mip + i));
                    }
                },
                [=, pipeline = m_pipeline](rdg::PassContext& context) {
                    const pyramid_shader::Set1 resources{
                        .source = context.get_view(source, source_range),
                        .mip0   = context.get_view(pyramid, get_mip(mip)),
                        .mip1   = context.get_view(pyramid, get_mip(mip + 1)),
                        .mip2   = context.get_view(pyramid, get_mip(mip + 2)),
                        .mip3   = context.get_view(pyramid, get_mip(mip + 3)),
                    };
                    if (pipeline) {
                        rhi::CommandBuffer& commands = context.get_command_buffer();
                        commands.bind_pipeline(pipeline);
                        commands.bind_resources(1, resources.get_bindings());
                        commands.set_root_constants(params);
                        commands.dispatch(
                            ((width >> mip) + GROUP_SIZE - 1) / GROUP_SIZE,
                            ((height >> mip) + GROUP_SIZE - 1) / GROUP_SIZE
                        );
                    }
                }
            );
        }

        return pyramid;
    }

} // namespace wmoge::render::detail
