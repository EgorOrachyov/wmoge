// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/debug_ui/debug_menu.hpp>
    #include <wmoge/rdg/render_graph.hpp>
    #include <wmoge/rhi/device.hpp>

namespace wmoge {

    /** @brief Draw the menu over the image. The pipeline is made from the engine shader `debug_ui`. */
    void add_debug_ui_pass(
        rdg::RenderGraph&           graph,
        rhi::Device&                device,
        rdg::TextureRef             output,
        const rhi::SwapchainInfo&   image,
        rhi::GraphicsPipelineHandle pipeline,
        const debug_ui::DebugMenu&  menu
    ) noexcept;

} // namespace wmoge

#endif
