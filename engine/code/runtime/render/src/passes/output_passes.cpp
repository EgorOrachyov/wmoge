// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "output_passes_internal.hpp"

#include <wmoge/engine/shaders/copy_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/tonemap_cs.generated.hpp>

namespace wmoge::render::detail {

    Status TonemapPass::initialize(PipelineCache& pipelines) noexcept {
        return pipelines.get(shaders::tonemap_cs::TONEMAP_PASS, m_pipeline);
    }

    rdg::TextureRef TonemapPass::add(const FrameBuild& frame, rdg::TextureRef light) const noexcept {
        const rdg::TextureRef color = frame.create_image("color", rhi::Format::Rgb10A2Unorm);
        frame.graph.add_pass(
            "tonemap",
            [&](rdg::PassBuilder& pass) {
                pass.read(light, rhi::ShaderStage::Compute);
                pass.write(color, rhi::ShaderStage::Compute);
            },
            [pipeline = m_pipeline, light, color, extent = frame.extent](rdg::PassContext& context) {
                const shaders::tonemap_cs::Set2 resources{
                    .light  = context.get_view(light),
                    .output = context.get_view(color),
                };
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(2, resources.get_bindings());
                    dispatch_image(commands, extent);
                }
            }
        );
        return color;
    }

    Status CopyPass::set_format(PipelineCache& pipelines, rhi::Format format) noexcept {
        m_is_srgb = rhi::get_format_info(format).is_srgb;
        return pipelines.get(shaders::copy_vs_ps::COPY_PASS, {.state = {}, .color_formats = {&format, 1}}, m_pipeline);
    }

    void CopyPass::add(rdg::RenderGraph& graph, rdg::TextureRef color, rdg::TextureRef target) const noexcept {
        const shaders::copy_vs_ps::Params params{.is_srgb_target = m_is_srgb ? 1u : 0u};
        graph.add_pass(
            "copy to target",
            [&](rdg::PassBuilder& pass) {
                pass.read(color, rhi::ShaderStage::Pixel);
                pass.render_target(0, target, rhi::LoadOp::DontCare);
            },
            [pipeline = m_pipeline, params, color](rdg::PassContext& context) {
                const shaders::copy_vs_ps::Set2 resources{.image = context.get_view(color)};
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(2, resources.get_bindings());
                    commands.set_root_constants(params);
                    commands.draw(3);
                }
            }
        );
    }

} // namespace wmoge::render::detail
