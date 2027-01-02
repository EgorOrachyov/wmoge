// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "reflections_pass_internal.hpp"

#include "../quality_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_panel.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/engine/shaders/reflections_combine_cs.generated.hpp>
#include <wmoge/engine/shaders/reflections_cs.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        namespace image_shader   = shaders::reflections_cs;
        namespace combine_shader = shaders::reflections_combine_cs;

        WG_TWEAKABLE(f32, REFLECTION_THICKNESS, 0.3f, 0.01f, 5.0f); ///< Meters. Rays farther behind a surface pass it.
        WG_TWEAKABLE(f32, REFLECTION_BLEND, 0.1f, 0.01f, 1.0f);     ///< Part of the new image on rough surfaces.

    } // namespace

#if WG_ENABLE_NON_RETAIL
    void draw_reflection_tuning(debug_ui::DebugPanel& panel) noexcept {
        panel.tweakable(REFLECTION_THICKNESS);
        panel.tweakable(REFLECTION_BLEND);
    }
#endif

    Status ReflectionsPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(image_shader::TRACE_PASS, m_trace));
        WG_TRY(pipelines.get(image_shader::SMOOTH_PASS, m_smooth));
        return pipelines.get(combine_shader::COMBINE_PASS, m_combine);
    }

    bool ReflectionsPass::uses_image(const RendererSettings& system, const Reflections& settings) noexcept {
        return settings.screen_space && settings.max_roughness > 0.0f
               && get_reflection_step_count(system.reflection_quality) > 0;
    }

    Result<ReflectionsPass::Result> ReflectionsPass::add(
        const FrameBuild&  frame,
        const GBuffer&     gbuffer,
        const Inputs&      inputs,
        const Reflections& settings,
        bool               uses_taa,
        ViewHistory&       history
    ) const noexcept {
        rdg::TextureRef image;
        if (inputs.pyramid && uses_image(frame.system.live_settings, settings)) {
            WG_TRY(history.import_reflections(frame.graph));
            image = add_image_passes(frame, gbuffer, inputs, settings, uses_taa, history);
        }

        const rdg::TextureRef reflections = image ? image : frame.system.textures.get_black();
        const rdg::TextureRef output      = frame.create_image("reflected light", LIGHT_FORMAT);
        const IndirectSet     indirect    = frame.get_indirect_set();
        frame.graph.add_pass(
            "combine reflections",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                for (const rdg::TextureRef texture : {inputs.light, inputs.occlusion, reflections}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(output, rhi::ShaderStage::Compute);
                indirect.read(pass, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_combine, extent = frame.extent, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                combine_shader::Set2 resources{};
                indirect.fill(context, resources);
                resources.gbuffer_color     = context.get_view(gbuffer.color);
                resources.gbuffer_normal    = context.get_view(gbuffer.normal);
                resources.gbuffer_surface   = context.get_view(gbuffer.surface);
                resources.gbuffer_object    = context.get_view(gbuffer.object);
                resources.depth             = context.get_view(gbuffer.depth);
                resources.ambient_occlusion = context.get_view(inputs.occlusion);
                resources.light             = context.get_view(inputs.light);
                resources.reflections       = context.get_view(reflections);
                resources.output            = context.get_view(output);
                run_image_shader(context, pipeline, extent, &common, resources);
            }
        );
        return Result{.light = output, .image = image};
    }

    rdg::TextureRef ReflectionsPass::add_image_passes(
        const FrameBuild&  frame,
        const GBuffer&     gbuffer,
        const Inputs&      inputs,
        const Reflections& settings,
        bool               uses_taa,
        ViewHistory&       history
    ) const noexcept {
        const rhi::Extent3D   half      = get_half_extent(frame.extent);
        const rdg::TextureRef black     = frame.system.textures.get_black();
        const rdg::TextureRef old       = history.get_old_reflections();
        const auto            add_image = [&](rdg::GraphName             name,
                                              rhi::ComputePipelineHandle pipeline,
                                              rdg::TextureRef            source,
                                              rdg::TextureRef            past,
                                              rdg::TextureRef            output) {
            const image_shader::Params params{
                .size          = {half.width, half.height},
                .step_count    = get_reflection_step_count(frame.system.live_settings.reflection_quality),
                .noise_frame   = uses_taa ? frame.system.frame : 0,
                .max_roughness = settings.max_roughness,
                .thickness     = REFLECTION_THICKNESS,
                .blend         = REFLECTION_BLEND,
                .has_history   = past != black ? 1u : 0u,
            };
            frame.graph.add_pass(
                name,
                [&](rdg::PassBuilder& pass) {
                    gbuffer.read(pass, rhi::ShaderStage::Compute);
                    for (const rdg::TextureRef texture : {gbuffer.motion, inputs.pyramid, source, past}) {
                        pass.read(texture, rhi::ShaderStage::Compute);
                    }

                    pass.write(output, rhi::ShaderStage::Compute);
                    frame.read_common_set(pass, rhi::ShaderStage::Compute);
                },
                [=,
                 pyramid = inputs.pyramid,
                 sampler = frame.system.textures.get_linear_clamp(),
                 common  = frame.get_common_set()](rdg::PassContext& context) {
                    const image_shader::Set2 resources{
                        .gbuffer_normal  = context.get_view(gbuffer.normal),
                        .gbuffer_surface = context.get_view(gbuffer.surface),
                        .gbuffer_motion  = context.get_view(gbuffer.motion),
                        .gbuffer_object  = context.get_view(gbuffer.object),
                        .depth           = context.get_view(gbuffer.depth),
                        .depth_pyramid   = context.get_view(pyramid),
                        .source          = context.get_view(source),
                        .history         = context.get_view(past),
                        .linear_clamp    = sampler,
                        .output          = context.get_view(output),
                    };
                    run_image_shader(context, pipeline, half, &common, resources, params);
                }
            );
        };

        const rdg::TextureRef hits =
            frame.graph.create_texture("reflected pixels", {.format = LIGHT_FORMAT, .extent = half});
        add_image("trace reflections", m_trace, inputs.light, black, hits);

        // Without noise that changes, old images would add nothing but delay.
        const rdg::TextureRef result = history.get_new_reflections();
        add_image("smooth reflections", m_smooth, hits, uses_taa && old ? old : black, result);
        return result;
    }

} // namespace wmoge::render::detail
