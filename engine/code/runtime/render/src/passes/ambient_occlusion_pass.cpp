// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "ambient_occlusion_pass_internal.hpp"

#include "../quality_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/ambient_occlusion_cs.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::ambient_occlusion_cs;

    } // namespace

    Status AmbientOcclusionPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(shader::TRACE_PASS, m_trace));
        WG_TRY(pipelines.get(shader::SMOOTH_PASS, m_smooth));
        return pipelines.get(shader::ENLARGE_PASS, m_enlarge);
    }

    rdg::TextureRef AmbientOcclusionPass::add(
        const FrameBuild&       frame,
        const GBuffer&          gbuffer,
        const AmbientOcclusion& settings,
        bool                    uses_taa
    ) const noexcept {
        const rdg::TextureRef white = frame.system.textures.get_white();
        if (settings.strength <= 0.0f || settings.radius <= 0.0f) {
            return white;
        }

        constexpr rhi::Format FORMAT = rhi::Format::R8Unorm;
        const rhi::Extent3D   half{.width = (frame.extent.width + 1) / 2, .height = (frame.extent.height + 1) / 2};
        const auto            quality = get_ambient_occlusion_quality(frame.system.live_settings.ambient_occlusion);
        const auto            add_pass =
            [&](rdg::GraphName name, rhi::ComputePipelineHandle pipeline, rdg::TextureRef source, rhi::Extent3D size) {
                const rdg::TextureRef output = frame.graph.create_texture(name, {.format = FORMAT, .extent = size});
                const shader::Params  params{
                    .size             = {size.width, size.height},
                    .slice_count      = quality.slice_count,
                    .step_count       = quality.step_count,
                    .radius           = settings.radius,
                    .strength         = settings.strength,
                    .pixels_per_meter = frame.view.size_scale * 0.5f * static_cast<f32>(frame.extent.height),
                    .noise_frame      = uses_taa ? frame.system.frame : 0,
                };
                frame.graph.add_pass(
                    name,
                    [&](rdg::PassBuilder& pass) {
                        pass.read(gbuffer.depth, rhi::ShaderStage::Compute);
                        pass.read(gbuffer.normal, rhi::ShaderStage::Compute);
                        pass.read(source, rhi::ShaderStage::Compute);
                        pass.write(output, rhi::ShaderStage::Compute);
                        frame.read_common_set(pass, rhi::ShaderStage::Compute);
                    },
                    [=, depth = gbuffer.depth, normal = gbuffer.normal, common = frame.get_common_set()](
                        rdg::PassContext& context
                    ) {
                        const shader::Set2 resources{
                            .depth          = context.get_view(depth),
                            .gbuffer_normal = context.get_view(normal),
                            .source         = context.get_view(source),
                            .output         = context.get_view(output),
                        };
                        run_image_shader(context, pipeline, size, &common, resources, params);
                    }
                );
                return output;
            };

        const rdg::TextureRef trace  = add_pass("trace occlusion", m_trace, white, half);
        const rdg::TextureRef smooth = add_pass("smooth occlusion", m_smooth, trace, half);
        return add_pass("ambient occlusion", m_enlarge, smooth, frame.extent);
    }

} // namespace wmoge::render::detail
