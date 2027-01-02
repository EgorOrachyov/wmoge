// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "debug_view_pass_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/try.hpp>
    #include <wmoge/engine/shaders/debug_fog_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_geometry_vs_ps.generated.hpp>
    #include <wmoge/engine/shaders/debug_histogram_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_history_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_sky_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_texture_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_view_cs.generated.hpp>

    #include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace fog_shader       = shaders::debug_fog_cs;
        namespace geometry_shader  = shaders::debug_geometry_vs_ps;
        namespace sky_shader       = shaders::debug_sky_cs;
        namespace histogram_shader = shaders::debug_histogram_cs;
        namespace history_shader   = shaders::debug_history_cs;
        namespace texture_shader   = shaders::debug_texture_cs;
        namespace surface_shader   = shaders::debug_view_cs;

        constexpr rhi::Format OUTPUT_FORMAT = rhi::Format::Rgb10A2Unorm;

    } // namespace

    Status DebugViewPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(surface_shader::VIEW_PASS, m_surface));
        WG_TRY(pipelines.get(fog_shader::VIEW_PASS, m_fog));
        WG_TRY(pipelines.get(sky_shader::VIEW_PASS, m_sky));
        WG_TRY(pipelines.get(sky_shader::CUBEMAP_PASS, m_sky_cubemap));
        WG_TRY(pipelines.get(texture_shader::VIEW_PASS, m_texture));
        WG_TRY(pipelines.get(history_shader::VIEW_PASS, m_history));
        WG_TRY(pipelines.get(histogram_shader::VIEW_PASS, m_histogram));
        WG_TRY(pipelines.get(
            geometry_shader::OVERDRAW_PASS,
            {.state = {}, .color_formats = {&OUTPUT_FORMAT, 1}},
            m_overdraw
        ));
        return pipelines.get(
            geometry_shader::WIREFRAME_PASS,
            {.state = {}, .color_formats = {&OUTPUT_FORMAT, 1}, .depth_format = DEPTH_FORMAT},
            m_wireframe
        );
    }

    rdg::TextureRef DebugViewPass::add(const FrameBuild& frame, const Inputs& inputs) const noexcept {
        const DebugView view = frame.system.debug.view.view;
        if (view == DebugView::None) {
            return inputs.color;
        }

        if (view == DebugView::Histogram) {
            return inputs.exposure.histogram ? add_histogram_view(frame, inputs) : inputs.color;
        }

        const rdg::TextureRef output = frame.create_image("debug view", OUTPUT_FORMAT);
        if (view == DebugView::Overdraw || view == DebugView::Wireframe) {
            add_geometry_view(frame, inputs.draws, output);
        } else if (view == DebugView::Texture) {
            add_texture_view(frame, output);
        } else if (view == DebugView::RejectedHistory) {
            add_history_view(frame, inputs, output);
        } else if (view == DebugView::Fog) {
            add_fog_view(frame, inputs.gbuffer.depth, output);
        } else if (view == DebugView::Clouds || view == DebugView::ReflectedSky) {
            add_sky_view(frame, inputs, output);
        } else {
            add_surface_view(frame, inputs, output);
        }

        return output;
    }

    void
    DebugViewPass::add_fog_view(const FrameBuild& frame, rdg::TextureRef depth, rdg::TextureRef output) const noexcept {
        const FogSet fog = frame.get_fog_set();
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                pass.read(depth, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                fog.read(pass, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_fog, extent = frame.extent, common = frame.get_common_set()](rdg::PassContext& context) {
                fog_shader::Set2 resources{};
                fog.fill(context, resources);
                resources.depth  = context.get_view(depth);
                resources.output = context.get_view(output);
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
    }

    void
    DebugViewPass::add_sky_view(const FrameBuild& frame, const Inputs& inputs, rdg::TextureRef output) const noexcept {
        const rdg::TextureRef empty  = frame.system.textures.get_black();
        const rdg::TextureRef depth  = inputs.gbuffer.depth;
        const rdg::TextureRef mask   = inputs.sky ? inputs.sky : empty;
        const rdg::TextureRef clouds = inputs.clouds ? inputs.clouds : empty;
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {depth, mask, clouds}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = frame.system.debug.view.view == DebugView::ReflectedSky ? m_sky_cubemap : m_sky,
             sampler  = frame.system.textures.get_linear_clamp(),
             extent   = frame.extent,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const sky_shader::Set2 resources{
                    .depth        = context.get_view(depth),
                    .mask         = context.get_view(mask),
                    .clouds       = context.get_view(clouds),
                    .linear_clamp = sampler,
                    .output       = context.get_view(output),
                };
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
    }

    void DebugViewPass::add_history_view(
        const FrameBuild& frame,
        const Inputs&     inputs,
        rdg::TextureRef   output
    ) const noexcept {
        const rdg::TextureRef old = inputs.old_image ? inputs.old_image : frame.system.textures.get_black();
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {inputs.light, inputs.gbuffer.depth, inputs.gbuffer.motion, old}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=,
             pipeline = m_history,
             light    = inputs.light,
             depth    = inputs.gbuffer.depth,
             motion   = inputs.gbuffer.motion,
             sampler  = frame.system.textures.get_linear_clamp(),
             extent   = frame.extent,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                const history_shader::Set2 resources{
                    .light        = context.get_view(light),
                    .depth        = context.get_view(depth),
                    .motion       = context.get_view(motion),
                    .history      = context.get_view(old),
                    .linear_clamp = sampler,
                    .output       = context.get_view(output),
                };
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
    }

    rdg::TextureRef DebugViewPass::add_histogram_view(const FrameBuild& frame, const Inputs& inputs) const noexcept {
        const rhi::Extent3D   extent = frame.output_extent;
        const rdg::TextureRef output =
            frame.graph.create_texture("debug view", {.format = OUTPUT_FORMAT, .extent = extent});
        const histogram_shader::Params params{
            .size         = {extent.width, extent.height},
            .min_ev       = inputs.settings.min_ev,
            .max_ev       = inputs.settings.max_ev,
            .compensation = inputs.settings.compensation,
        };
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                pass.read(inputs.color, rhi::ShaderStage::Compute);
                pass.read(inputs.exposure.histogram, rhi::ShaderStage::Compute);
                pass.read(inputs.exposure.state, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_histogram, color = inputs.color, exposure = inputs.exposure](rdg::PassContext& context) {
                const histogram_shader::Set1 resources{
                    .color     = context.get_view(color),
                    .histogram = {.buffer = context.get_buffer(exposure.histogram)},
                    .exposure  = {.buffer = exposure.state_buffer},
                    .output    = context.get_view(output),
                };
                run_image_shader(context, pipeline, extent, nullptr, resources, params);
            }
        );
        return output;
    }

    void DebugViewPass::add_surface_view(
        const FrameBuild& frame,
        const Inputs&     inputs,
        rdg::TextureRef   output
    ) const noexcept {
        const GBuffer&               gbuffer = inputs.gbuffer;
        const DebugViewDesc&         desc    = frame.system.debug.view;
        const surface_shader::Params params{
            .view           = static_cast<u32>(desc.view),
            .depth_range    = std::max(desc.depth_range, 0.001f),
            .focus_strength = inputs.focus.strength,
            .focus_depth    = inputs.focus.focus_depth,
        };
        const IndirectSet indirect = frame.get_indirect_set();
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                indirect.read(pass, rhi::ShaderStage::Compute);
                pass.read(gbuffer.motion, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_surface, extent = frame.extent, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                surface_shader::Set2 resources{};
                indirect.fill(context, resources);
                resources.gbuffer_color   = context.get_view(gbuffer.color);
                resources.gbuffer_normal  = context.get_view(gbuffer.normal);
                resources.gbuffer_surface = context.get_view(gbuffer.surface);
                resources.gbuffer_motion  = context.get_view(gbuffer.motion);
                resources.gbuffer_light   = context.get_view(gbuffer.light);
                resources.gbuffer_object  = context.get_view(gbuffer.object);
                resources.depth           = context.get_view(gbuffer.depth);
                resources.output          = context.get_view(output);
                run_image_shader(context, pipeline, extent, &common, resources, params);
            }
        );
    }

    void DebugViewPass::add_texture_view(const FrameBuild& frame, rdg::TextureRef output) const noexcept {
        const DebugViewDesc& desc     = frame.system.debug.view;
        const auto&          textures = frame.system.debug.textures;
        const auto* const    entry    = std::ranges::find(textures, StringView(desc.texture), &DebugTexture::name);
        if (entry == textures.end()) {
            frame.graph.add_pass(
                "debug view",
                [&](rdg::PassBuilder& pass) { pass.render_target(0, output, rhi::LoadOp::Clear); },
                [](rdg::PassContext&) {}
            );
            return;
        }

        const rhi::TextureRange      range{.base_mip = std::min(desc.mip, entry->mip_count - 1), .mip_count = 1};
        const texture_shader::Params params{
            .size    = {frame.extent.width, frame.extent.height},
            .mip     = 0,
            .channel = static_cast<u32>(desc.channel),
            .minimum = desc.minimum,
            .maximum = desc.maximum,
        };
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                pass.read(entry->texture, rhi::ShaderStage::Compute, range);
                pass.write(output, rhi::ShaderStage::Compute);
            },
            [pipeline = m_texture, params, image = entry->texture, range, output, extent = frame.extent](
                rdg::PassContext& context
            ) {
                const texture_shader::Set1 resources{
                    .image  = context.get_view(image, range),
                    .output = context.get_view(output),
                };
                run_image_shader(context, pipeline, extent, nullptr, resources, params);
            }
        );
    }

    void DebugViewPass::add_geometry_view(
        const FrameBuild& frame,
        const ViewDraws&  draws,
        rdg::TextureRef   output
    ) const noexcept {
        const bool            is_wireframe = frame.system.debug.view.view == DebugView::Wireframe;
        const rdg::TextureRef depth =
            is_wireframe ? frame.create_image("debug depth", DEPTH_FORMAT) : rdg::TextureRef();
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                pass.render_target(0, output, rhi::LoadOp::Clear);
                if (is_wireframe) {
                    pass.depth_target(depth, rdg::DepthAccess::ReadWrite, rhi::LoadOp::Clear);
                }

                draws.read(pass);
                pass.read_index(frame.system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [&system = frame.system,
             draws,
             pipeline = is_wireframe ? m_wireframe : m_overdraw,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                record_draws(context, system, draws, pipeline, common);
            }
        );
    }

} // namespace wmoge::render::detail

#endif
