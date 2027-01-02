// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    void GBuffer::read(rdg::PassBuilder& pass, Flags<rhi::ShaderStage> stages) const {
        for (const rdg::TextureRef texture : {color, normal, surface, light, object, depth}) {
            pass.read(texture, stages);
        }
    }

    GBuffer
    GBufferPass::add(const FrameBuild& frame, const ViewDraws& draws, rdg::TextureRef occluder_depth) const noexcept {
        const GBuffer gbuffer{
            .color   = frame.create_image("gbuffer color", GBuffer::COLOR_FORMATS[0]),
            .normal  = frame.create_image("gbuffer normal", GBuffer::COLOR_FORMATS[1]),
            .surface = frame.create_image("gbuffer surface", GBuffer::COLOR_FORMATS[2]),
            .motion  = frame.create_image("gbuffer motion", GBuffer::COLOR_FORMATS[3]),
            .light   = frame.create_image("gbuffer light", GBuffer::COLOR_FORMATS[4]),
            .object  = frame.create_image("gbuffer object", GBuffer::COLOR_FORMATS[5]),
            .depth   = occluder_depth ? occluder_depth : frame.create_image("depth", DEPTH_FORMAT),
        };
        add_draw_pass(frame, "gbuffer", draws, DrawPass::GBuffer, [&](rdg::PassBuilder& pass) {
            // Passes ignore pixels without depth, but effects filter motion and light across edges.
            pass.render_target(0, gbuffer.color, rhi::LoadOp::DontCare);
            pass.render_target(1, gbuffer.normal, rhi::LoadOp::DontCare);
            pass.render_target(2, gbuffer.surface, rhi::LoadOp::DontCare);
            pass.render_target(3, gbuffer.motion, rhi::LoadOp::Clear);
            pass.render_target(4, gbuffer.light, rhi::LoadOp::Clear);
            pass.render_target(5, gbuffer.object, rhi::LoadOp::Clear);
            pass.depth_target(
                gbuffer.depth,
                rdg::DepthAccess::ReadWrite,
                occluder_depth ? rhi::LoadOp::Load : rhi::LoadOp::Clear
            );
        });
        return gbuffer;
    }

} // namespace wmoge::render::detail
