// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "gbuffer_pass_internal.hpp"

namespace wmoge::render::detail {

    /** @brief Adds light without highlights and shadows to the G-buffer. */
    class FakeLightPass {
    public:
        explicit FakeLightPass(RenderSystemState& system) noexcept
            : m_system(system),
              m_visible(system.allocator) {}

        Status initialize() noexcept;
        Status add(const FrameBuild& frame, const GBuffer& gbuffer) noexcept;

    private:
        RenderSystemState&          m_system;
        rhi::GraphicsPipelineHandle m_pipeline;
        Array<u32>                  m_visible;
    };

} // namespace wmoge::render::detail
