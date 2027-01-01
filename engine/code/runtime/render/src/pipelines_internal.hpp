// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/optional.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/shader/shader_library.hpp>

namespace wmoge::render::detail {

    /** @brief Parts of a graphics pipeline that depend on its use. */
    struct PipelineUse {
        u32                     option_index = 0;
        StringView              state; ///< Name of a state in the shader declaration. Empty if there is only one.
        Span<const rhi::Format> color_formats;
        rhi::Format             depth_format = rhi::Format::Undefined;
    };

    /** @brief Create pipelines from a library. The caller destroys them. */
    [[nodiscard]] Result<rhi::GraphicsPipelineHandle> create_graphics_pipeline(
        rhi::Device&                 device,
        const shader::ShaderLibrary& library,
        const shader::PassId&        pass,
        const PipelineUse&           use
    ) noexcept;
    [[nodiscard]] Result<rhi::ComputePipelineHandle> create_compute_pipeline(
        rhi::Device&                 device,
        const shader::ShaderLibrary& library,
        const shader::PassId&        pass,
        u32                          option_index = 0
    ) noexcept;

    /** @brief Destroy a pipeline if it exists. */
    template<typename H>
    void destroy_pipeline(rhi::Device& device, H& pipeline) noexcept {
        if (pipeline) {
            device.destroy(pipeline);
            pipeline = {};
        }
    }

} // namespace wmoge::render::detail
