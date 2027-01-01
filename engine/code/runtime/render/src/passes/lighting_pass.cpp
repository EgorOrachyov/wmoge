// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "lighting_pass_internal.hpp"

#include <wmoge/engine/shaders/lighting_cs.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::lighting_cs;

    } // namespace

    Status LightingPass::initialize(PipelineCache& pipelines) noexcept {
        return pipelines.get(shader::LIGHTING_PASS, m_pipeline);
    }

    rdg::TextureRef LightingPass::add(const FrameBuild& frame, const GBuffer& gbuffer) const noexcept {
        const rdg::TextureRef light = frame.create_image("light", LIGHT_FORMAT);
        frame.graph.add_pass(
            "lighting",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                pass.write(light, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [pipeline = m_pipeline, gbuffer, light, extent = frame.extent, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const shader::Set2 resources{
                    .gbuffer_color   = context.get_view(gbuffer.color),
                    .gbuffer_normal  = context.get_view(gbuffer.normal),
                    .gbuffer_surface = context.get_view(gbuffer.surface),
                    .gbuffer_light   = context.get_view(gbuffer.light),
                    .gbuffer_object  = context.get_view(gbuffer.object),
                    .depth           = context.get_view(gbuffer.depth),
                    .output          = context.get_view(light),
                };
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, common.get_bindings());
                    commands.bind_resources(2, resources.get_bindings());
                    dispatch_image(commands, extent);
                }
            }
        );
        return light;
    }

} // namespace wmoge::render::detail
