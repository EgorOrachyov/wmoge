// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "debug_view_pass_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/try.hpp>
    #include <wmoge/engine/shaders/debug_geometry_vs_ps.generated.hpp>
    #include <wmoge/engine/shaders/debug_texture_cs.generated.hpp>
    #include <wmoge/engine/shaders/debug_view_cs.generated.hpp>

    #include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace geometry_shader = shaders::debug_geometry_vs_ps;
        namespace texture_shader  = shaders::debug_texture_cs;
        namespace surface_shader  = shaders::debug_view_cs;

        constexpr rhi::Format OUTPUT_FORMAT = rhi::Format::Rgb10A2Unorm;

    } // namespace

    Status DebugViewPass::initialize(PipelineCache& pipelines) noexcept {
        WG_TRY(pipelines.get(surface_shader::VIEW_PASS, m_surface));
        WG_TRY(pipelines.get(texture_shader::VIEW_PASS, m_texture));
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

    rdg::TextureRef DebugViewPass::add(
        const FrameBuild& frame,
        const GBuffer&    gbuffer,
        const DrawLists&  draws,
        rdg::TextureRef   color
    ) const noexcept {
        const DebugView view = frame.system.debug.view.view;
        if (view == DebugView::None) {
            return color;
        }

        const rdg::TextureRef output = frame.create_image("debug view", OUTPUT_FORMAT);
        if (view == DebugView::Overdraw || view == DebugView::Wireframe) {
            add_geometry_view(frame, draws, output);
        } else if (view == DebugView::Texture) {
            add_texture_view(frame, output);
        } else {
            add_surface_view(frame, gbuffer, output);
        }

        return output;
    }

    void DebugViewPass::add_surface_view(
        const FrameBuild& frame,
        const GBuffer&    gbuffer,
        rdg::TextureRef   output
    ) const noexcept {
        const DebugViewDesc&         desc = frame.system.debug.view;
        const surface_shader::Params params{
            .view        = static_cast<u32>(desc.view),
            .depth_range = std::max(desc.depth_range, 0.001f),
        };
        frame.graph.add_pass(
            "debug view",
            [&](rdg::PassBuilder& pass) {
                gbuffer.read(pass, rhi::ShaderStage::Compute);
                pass.read(gbuffer.motion, rhi::ShaderStage::Compute);
                pass.write(output, rhi::ShaderStage::Compute);
                frame.read_common_set(pass, rhi::ShaderStage::Compute);
            },
            [pipeline = m_surface, params, gbuffer, output, extent = frame.extent, common = frame.get_common_set()](
                rdg::PassContext& context
            ) {
                const surface_shader::Set2 resources{
                    .gbuffer_color   = context.get_view(gbuffer.color),
                    .gbuffer_normal  = context.get_view(gbuffer.normal),
                    .gbuffer_surface = context.get_view(gbuffer.surface),
                    .gbuffer_motion  = context.get_view(gbuffer.motion),
                    .gbuffer_light   = context.get_view(gbuffer.light),
                    .gbuffer_object  = context.get_view(gbuffer.object),
                    .depth           = context.get_view(gbuffer.depth),
                    .output          = context.get_view(output),
                };
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, common.get_bindings());
                    commands.bind_resources(2, resources.get_bindings());
                    commands.set_root_constants(params);
                    dispatch_image(commands, extent);
                }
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
                if (pipeline) {
                    rhi::CommandBuffer& commands = context.get_command_buffer();
                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(1, resources.get_bindings());
                    commands.set_root_constants(params);
                    dispatch_image(commands, extent);
                }
            }
        );
    }

    void DebugViewPass::add_geometry_view(
        const FrameBuild& frame,
        const DrawLists&  draws,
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

                pass.read_index(frame.system.geometry.get_buffer(GeometryStream::Indices).ref);
                frame.read_common_set(pass);
            },
            [&system = frame.system,
             &draws,
             pipeline = is_wireframe ? m_wireframe : m_overdraw,
             common   = frame.get_common_set()](rdg::PassContext& context) {
                record_draws(
                    context.get_command_buffer(),
                    system,
                    draws.get_opaque(),
                    pipeline,
                    common,
                    draws.get_items()
                );
            }
        );
    }

} // namespace wmoge::render::detail

#endif
