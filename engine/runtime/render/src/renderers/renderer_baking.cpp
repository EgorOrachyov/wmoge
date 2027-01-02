// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "renderer_baking_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/material_bake_cs.generated.hpp>

namespace wmoge::render {

    using namespace detail;
    namespace bake_shader = shaders::material_bake_cs;

    Result<Renderer*> create_renderer_baking(RenderSystem& system, Allocator& allocator, const RendererDesc& desc) {
        return make_renderer<RendererBaking>(system, allocator, desc);
    }

    RendererBaking::RendererBaking(Allocator& allocator, RenderSystemState& system) noexcept
        : m_system(system),
          m_draws(allocator) {}

    RendererBaking::~RendererBaking() = default;

    Status RendererBaking::initialize(const RenderTarget& target) noexcept {
        WG_TRY(m_draws.initialize(m_system.settings));
        WG_TRY(m_system.pipeline_cache.get(bake_shader::SPLIT_PASS, m_split));
        return set_target(target);
    }

    Status RendererBaking::set_target(const RenderTarget& target) noexcept {
        if (target.width < 2 || target.height == 0 || target.format != rhi::Format::Rgba16Float) {
            return StatusCode::InvalidArgument;
        }

        m_target = target;
        return StatusCode::Ok;
    }

    Status RendererBaking::render(const RenderContext& context) noexcept {
        WG_PROFILE_SCOPE("RendererBaking::render");
        ViewState           view;
        ViewHistory         history(m_system.device);
        const rhi::Extent3D extent{.width = m_target.width / 2, .height = m_target.height};
        WG_TRY(make_view(m_system, context, {.ev = 0.0f}, {.extent = extent}, history, view));
        const FrameBuild frame{
            .graph         = context.graph,
            .system        = m_system,
            .scene         = context.scene.get_state(),
            .view          = view,
            .extent        = extent,
            .output_extent = extent,
        };
        WG_TRY(m_draws.update(frame, DrawLists::Selection::All));
        const GBuffer             gbuffer = GBufferPass().add(frame, m_draws.get_opaque(), {});
        const bake_shader::Params params{
            .size           = {extent.width, extent.height},
            .emission_scale = 1.0f / view.gpu.exposure,
        };
        context.graph.add_pass(
            "material bake",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {gbuffer.color, gbuffer.light, gbuffer.depth}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                pass.write(context.target, rhi::ShaderStage::Compute);
            },
            [=, pipeline = m_split, target = context.target](rdg::PassContext& pass) {
                const bake_shader::Set1 resources{
                    .gbuffer_color = pass.get_view(gbuffer.color),
                    .gbuffer_light = pass.get_view(gbuffer.light),
                    .depth         = pass.get_view(gbuffer.depth),
                    .output        = pass.get_view(target),
                };
                run_image_shader(pass, pipeline, extent, nullptr, resources, params);
            }
        );
        return StatusCode::Ok;
    }

} // namespace wmoge::render
