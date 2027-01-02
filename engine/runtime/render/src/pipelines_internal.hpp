// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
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

    /**
     * @brief Creates each pipeline of the engine shaders once. Renderers share them until the render system ends.
     * Without a library, which only the null device allows, all pipelines stay null.
     */
    class PipelineCache {
    public:
        explicit PipelineCache(rhi::Device& device) noexcept
            : m_device(device) {}
        ~PipelineCache();

        PipelineCache(const PipelineCache&)            = delete;
        PipelineCache& operator=(const PipelineCache&) = delete;

        void set_library(const shader::ShaderLibrary& library) noexcept { m_library = &library; }

        Status get(const shader::PassId& pass, rhi::ComputePipelineHandle& out_pipeline, u32 option_index = 0) noexcept;
        Status
        get(const shader::PassId& pass, const PipelineUse& use, rhi::GraphicsPipelineHandle& out_pipeline) noexcept;

    private:
        struct Key {
            StringView  shader; ///< Literals of generated headers and effects.
            StringView  pass;
            StringView  state;
            u32         option_index                          = 0;
            rhi::Format color_formats[rhi::MAX_COLOR_TARGETS] = {};
            rhi::Format depth_format                          = rhi::Format::Undefined;

            bool operator==(const Key&) const noexcept = default;
        };

        struct ComputeEntry {
            Key                        key;
            rhi::ComputePipelineHandle pipeline;
        };

        struct GraphicsEntry {
            Key                         key;
            rhi::GraphicsPipelineHandle pipeline;
        };

        rhi::Device&                   m_device;
        const shader::ShaderLibrary*   m_library = nullptr;
        FixedArray<ComputeEntry, 128>  m_compute;
        FixedArray<GraphicsEntry, 128> m_graphics;
    };

    /** @brief Destroy a pipeline if it exists. */
    template<typename H>
    void destroy_pipeline(rhi::Device& device, H& pipeline) noexcept {
        if (pipeline) {
            device.destroy(pipeline);
            pipeline = {};
        }
    }

} // namespace wmoge::render::detail
