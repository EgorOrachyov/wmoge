// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "upscaler_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/upscaler_inputs_cs.generated.hpp>

#include <memory>

namespace wmoge::render {

    Upscaler::Upscaler() noexcept = default;
    Upscaler::~Upscaler()         = default;

} // namespace wmoge::render

namespace wmoge::render::detail {

    namespace shader = shaders::upscaler_inputs_cs;

    UpscalerPass::~UpscalerPass() {
        if (m_upscaler != nullptr) {
            std::destroy_at(m_upscaler);
            m_system.allocator.deallocate(m_upscaler);
        }
    }

    Status UpscalerPass::initialize() noexcept {
        const UpscalerType& type = m_system.upscaler;
        if (type.create == nullptr) {
            return StatusCode::Ok;
        }

        WG_TRY(m_system.pipeline_cache.get(shader::PREPARE_PASS, m_pipeline));
        const auto upscaler = type.create(m_system.device, m_system.allocator, type.shaders);
        WG_TRY(upscaler.status());
        m_upscaler = upscaler.value();
        return StatusCode::Ok;
    }

    Result<rdg::TextureRef> UpscalerPass::add(
        const FrameBuild&      frame,
        const TaaPass::Inputs& inputs,
        const Jitter&          jitter,
        bool                   is_cut
    ) noexcept {
        const rdg::TextureRef motion          = frame.create_image("complete motion", rhi::Format::Rg16Float);
        const rdg::BufferRef  exposure_change = frame.graph.create_buffer("exposure change", {.size = sizeof(f32)});
        frame.graph.add_pass(
            "prepare upscaler",
            [&](rdg::PassBuilder& pass) {
                pass.read(inputs.depth, rhi::ShaderStage::Compute);
                pass.read(inputs.motion, rhi::ShaderStage::Compute);
                pass.write(motion, rhi::ShaderStage::Compute);
                pass.write(exposure_change, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_pipeline,
             extent   = frame.extent,
             depth    = inputs.depth,
             source   = inputs.motion,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const shader::Set2 resources{
                    .depth           = context.get_view(depth),
                    .gbuffer_motion  = context.get_view(source),
                    .motion          = context.get_view(motion),
                    .exposure_change = {.buffer = context.get_buffer(exposure_change)},
                };
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );

        const auto image = m_upscaler->add({
            .graph           = frame.graph,
            .light           = inputs.light,
            .depth           = inputs.depth,
            .motion          = motion,
            .reactive        = inputs.reactive,
            .exposure_change = exposure_change,
            .extent          = frame.extent,
            .output_extent   = frame.output_extent,
            .jitter          = jitter.offset,
            .jitter_count    = jitter.count,
            .near_distance   = frame.view.gpu.near_distance,
            .is_cut          = is_cut || !m_has_history,
        });
        m_has_history    = static_cast<bool>(image);
        return image;
    }

} // namespace wmoge::render::detail
