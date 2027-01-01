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

    rdg::TextureRef
    LightingPass::add(const FrameBuild& frame, const GBuffer& gbuffer, rdg::TextureRef occlusion) const noexcept {
        const rdg::TextureRef light = frame.create_image("light", LIGHT_FORMAT);
        frame.graph.add_pass(
            "lighting",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                pass.read(occlusion, rhi::ShaderStage::Compute);
                pass.write(light, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_pipeline,
             sampler  = frame.system.textures.get_linear_clamp(),
             extent   = frame.extent,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const shader::Set2 resources{
                    .gbuffer_color     = context.get_view(gbuffer.color),
                    .gbuffer_normal    = context.get_view(gbuffer.normal),
                    .gbuffer_surface   = context.get_view(gbuffer.surface),
                    .gbuffer_light     = context.get_view(gbuffer.light),
                    .gbuffer_object    = context.get_view(gbuffer.object),
                    .depth             = context.get_view(gbuffer.depth),
                    .ambient_occlusion = context.get_view(occlusion),
                    .linear_clamp      = sampler,
                    .output            = context.get_view(light),
                };
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
        return light;
    }

} // namespace wmoge::render::detail
