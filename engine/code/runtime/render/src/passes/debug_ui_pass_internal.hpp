// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/render/render_system.hpp>

#if WG_ENABLE_NON_RETAIL

namespace wmoge::render::detail {

    class RenderSystemState;

    /** @brief Draws the quads of the debug UI. The pipeline follows the format of the target. */
    class DebugUiPass {
    public:
        explicit DebugUiPass(RenderSystemState& system) noexcept
            : m_system(system) {}
        ~DebugUiPass();

        DebugUiPass(const DebugUiPass&)            = delete;
        DebugUiPass& operator=(const DebugUiPass&) = delete;

        Status add(const DebugUiContext& context) noexcept;

    private:
        RenderSystemState&          m_system;
        rhi::GraphicsPipelineHandle m_pipeline;
        rhi::Format                 m_format = rhi::Format::Undefined;
    };

} // namespace wmoge::render::detail

#endif
