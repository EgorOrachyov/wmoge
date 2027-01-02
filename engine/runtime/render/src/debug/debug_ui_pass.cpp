// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "debug_ui_pass_internal.hpp"

#if WG_ENABLE_NON_RETAIL

    #include "../passes/frame_build_internal.hpp"

    #include <wmoge/core/try.hpp>
    #include <wmoge/engine/shaders/debug_ui_vs_ps.generated.hpp>

namespace wmoge::render::detail {

    Status DebugUiPass::add(const DebugUiContext& context) noexcept {
        namespace shader = shaders::debug_ui_vs_ps;

        if (context.quads.empty() || m_system.get_library() == nullptr) {
            return StatusCode::Ok;
        }

        if (context.size.format != m_format) {
            WG_TRY(m_system.pipeline_cache.get(
                shader::DEBUG_UI_PASS,
                {.state = {}, .color_formats = {&context.size.format, 1}},
                m_pipeline
            ));
            m_format = context.size.format;
        }

        static_assert(sizeof(debug_ui::DebugQuad) == sizeof(shader::Quad));
        const auto quads = copy_to_frame(m_system.device, std::as_bytes(context.quads));
        WG_TRY(quads.status());

        const shader::Params params{
            .pixel_to_clip =
                {2.0f / static_cast<f32>(context.size.width), 2.0f / static_cast<f32>(context.size.height)},
            .is_srgb_target = rhi::get_format_info(m_format).is_srgb ? 1u : 0u,
        };
        const shader::Set1 resources{.quads = quads.value()};
        context.graph.add_pass(
            "debug ui",
            [&](rdg::PassBuilder& pass) { pass.render_target(0, context.target, rhi::LoadOp::Load); },
            [this, params, resources, count = static_cast<u32>(context.quads.size())](rdg::PassContext& pass) {
                rhi::CommandBuffer& commands = pass.get_command_buffer();
                commands.bind_pipeline(m_pipeline);
                commands.bind_resources(1, resources.get_bindings());
                commands.set_root_constants(params);
                commands.draw(6, count);
            }
        );
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail

#endif
