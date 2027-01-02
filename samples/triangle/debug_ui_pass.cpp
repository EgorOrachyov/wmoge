// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "debug_ui_pass.hpp"

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/engine/shaders/debug_ui_vs_ps.generated.hpp>

    #include <cstring>

namespace wmoge {

    void add_debug_ui_pass(
        rdg::RenderGraph&           graph,
        rhi::Device&                device,
        rdg::TextureRef             output,
        const rhi::SwapchainInfo&   image,
        rhi::GraphicsPipelineHandle pipeline,
        const debug_ui::DebugMenu&  menu
    ) noexcept {
        namespace shader = shaders::debug_ui_vs_ps;

        const Span<const debug_ui::DebugQuad> quads = menu.get_quads();
        if (quads.empty()) {
            return;
        }

        static_assert(sizeof(debug_ui::DebugQuad) == sizeof(shader::Quad));
        const auto memory = device.allocate_frame_data(quads.size_bytes());
        if (!memory) {
            return; // The menu is missing in this frame.
        }

        std::memcpy(memory.value().data.data(), quads.data(), quads.size_bytes());
        const shader::Params params{
            .pixel_to_clip  = {2.0f / static_cast<f32>(image.width), 2.0f / static_cast<f32>(image.height)},
            .is_srgb_target = rhi::get_format_info(image.format).is_srgb ? 1u : 0u,
        };
        const shader::Set1 resources{
            .quads = {.buffer = memory.value().buffer, .offset = memory.value().offset, .size = quads.size_bytes()},
        };
        graph.add_pass(
            "debug ui",
            [&](rdg::PassBuilder& pass) { pass.render_target(0, output, rhi::LoadOp::Load); },
            [params, resources, pipeline, count = static_cast<u32>(quads.size())](rdg::PassContext& context) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                commands.bind_pipeline(pipeline);
                commands.bind_resources(1, resources.get_bindings());
                commands.set_root_constants(params);
                commands.draw(6, count);
            }
        );
    }

} // namespace wmoge

#endif
