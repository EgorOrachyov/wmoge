// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "frame_build_internal.hpp"
#include "taa_pass_internal.hpp"

#include <wmoge/render/upscaler.hpp>

namespace wmoge::render::detail {

    /** @brief Runs the upscaler of a plugin instead of TAA. */
    class UpscalerPass {
    public:
        explicit UpscalerPass(RenderSystemState& system) noexcept
            : m_system(system) {}
        ~UpscalerPass();

        UpscalerPass(const UpscalerPass&)            = delete;
        UpscalerPass& operator=(const UpscalerPass&) = delete;

        /** @brief Create the upscaler if the render system knows one. */
        Status initialize() noexcept;

        [[nodiscard]] bool exists() const noexcept { return m_upscaler != nullptr; }

        /** @brief Return the image for the next effects with the size of the target. */
        [[nodiscard]] Result<rdg::TextureRef>
        add(const FrameBuild& frame, const TaaPass::Inputs& inputs, const Jitter& jitter, bool is_cut) noexcept;

        /** @brief Forget the last images, because another antialiasing runs in this frame. */
        void skip() noexcept { m_has_history = false; }

    private:
        RenderSystemState&         m_system;
        rhi::ComputePipelineHandle m_pipeline;
        Upscaler*                  m_upscaler    = nullptr;
        bool                       m_has_history = false;
    };

} // namespace wmoge::render::detail
