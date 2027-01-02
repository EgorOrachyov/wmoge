// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "motion_blur_pass_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/motion_blur_cs.generated.hpp>

#include <algorithm>
#include <cmath>

namespace wmoge::render::detail {

    namespace {

        namespace shader = shaders::motion_blur_cs;

    } // namespace

    Status MotionBlurPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(shader::MEASURE_PASS, m_measure));
        WG_TRY(pipelines.get(shader::SPREAD_PASS, m_spread));
        return pipelines.get(shader::BLUR_PASS, m_blur);
    }

    MotionBlurPass::Result
    MotionBlurPass::add(const FrameBuild& frame, const Inputs& inputs, const MotionBlur& settings) const noexcept {
        const bool is_on = frame.system.live_settings.motion_blur && settings.shutter_time > 0.0f
                           && settings.max_radius > 0.0f && inputs.delta_time > 0.0f;
        if (!is_on) {
            return {.image = inputs.image};
        }

        const rhi::Extent3D extent     = inputs.extent;
        const f32           max_radius = settings.max_radius * static_cast<f32>(extent.height);

        // A blur reaches at most into the next tile.
        const u32           tile_size = std::max(static_cast<u32>(std::ceil(max_radius)), 1u);
        const rhi::Extent3D tile_count{
            .width  = (extent.width + tile_size - 1) / tile_size,
            .height = (extent.height + tile_size - 1) / tile_size,
        };
        const rdg::TextureRef black    = frame.system.textures.get_black();
        const auto            add_pass = [&](rdg::GraphName             name,
                                             rhi::ComputePipelineHandle pipeline,
                                             rdg::TextureRef            source,
                                             rdg::TextureRef            tiles,
                                             rdg::GraphName             output_name,
                                             const rhi::Extent3D&       size) {
            const rdg::TextureRef output =
                frame.graph.create_texture(output_name, {.format = LIGHT_FORMAT, .extent = size});
            const shader::Params params{
                .size       = {size.width, size.height},
                .image_size = {extent.width, extent.height},
                .open_part  = settings.shutter_time / inputs.delta_time,
                .max_radius = max_radius,
                .tile_size  = tile_size,
            };
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                    for (const rdg::TextureRef texture : {source, tiles, inputs.depth, inputs.motion}) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    pass.write(output, rhi::ShaderStage::Compute);
                },
                [=,
                 depth   = inputs.depth,
                 motion  = inputs.motion,
                 sampler = frame.system.textures.get_linear_clamp(),
                 common  = frame.get_common_set()](rdg::PassContext& context) {
                    const shader::Set2 resources{
                        .source       = context.get_view(source),
                        .depth        = context.get_view(depth),
                        .motion       = context.get_view(motion),
                        .tiles        = context.get_view(tiles),
                        .linear_clamp = sampler,
                        .output       = context.get_view(output),
                    };
                    run_image_shader(context, pipeline, size, &common, resources, params);
                }
            );
            return output;
        };
        const rdg::TextureRef measured =
            add_pass("measure motion", m_measure, black, black, "motion of tiles", tile_count);
        const rdg::TextureRef tiles =
            add_pass("spread motion", m_spread, measured, black, "motion around tiles", tile_count);
        return {
            .image = add_pass("motion blur", m_blur, inputs.image, tiles, "motion blur", extent),
            .tiles = tiles,
        };
    }

} // namespace wmoge::render::detail
