// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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
        const rdg::TextureRef light    = frame.create_image("light", LIGHT_FORMAT);
        const IndirectSet     indirect = frame.get_indirect_set();
        frame.graph.add_pass(
            "lighting",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                pass.read(occlusion, rhi::ShaderStage::Compute);
                pass.write(light, rhi::ShaderStage::Compute);
                indirect.read(pass, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_pipeline, extent = frame.extent, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                shader::Set2 resources{};
                indirect.fill(context, resources);
                resources.gbuffer_color     = context.get_view(gbuffer.color);
                resources.gbuffer_normal    = context.get_view(gbuffer.normal);
                resources.gbuffer_surface   = context.get_view(gbuffer.surface);
                resources.gbuffer_light     = context.get_view(gbuffer.light);
                resources.gbuffer_object    = context.get_view(gbuffer.object);
                resources.depth             = context.get_view(gbuffer.depth);
                resources.ambient_occlusion = context.get_view(occlusion);
                resources.output            = context.get_view(light);
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
        return light;
    }

} // namespace wmoge::render::detail
