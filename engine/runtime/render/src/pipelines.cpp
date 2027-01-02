// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"
#include "pipelines_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        /** @brief Shader that ends with the scope, because pipelines do not need it. */
        class ScopedShader {
        public:
            explicit ScopedShader(rhi::Device& device) noexcept
                : m_device(device) {}
            ~ScopedShader() {
                if (m_handle) {
                    m_device.destroy(m_handle);
                }
            }

            ScopedShader(const ScopedShader&)            = delete;
            ScopedShader& operator=(const ScopedShader&) = delete;

            Status create(const rhi::ShaderDesc& desc) noexcept {
                const auto shader = m_device.create_shader(desc);
                WG_TRY(shader.status());
                m_handle = shader.value();
                return StatusCode::Ok;
            }

            [[nodiscard]] rhi::ShaderHandle get() const noexcept { return m_handle; }

        private:
            rhi::Device&      m_device;
            rhi::ShaderHandle m_handle;
        };

        Result<const shader::format::Variant*>
        find_variant(const shader::ShaderLibrary& library, const shader::PassId& id, u32 option_index) noexcept {
            const auto pass = library.find_pass(id);
            if (!pass) {
                WG_LOG_ERROR(
                    LOG_RENDER,
                    "Shader {}, pass {}: {}. Rebuild the target wmoge_shaders",
                    id.shader,
                    id.pass,
                    to_string(pass.status().get_code())
                );
                return pass.status();
            }

            const shader::format::Variant* const variant = library.find_variant(*pass.value(), option_index);
            if (variant == nullptr) {
                WG_LOG_ERROR(LOG_RENDER, "Shader {}, pass {} has no variant {}", id.shader, id.pass, option_index);
                return StatusCode::NotFound;
            }

            return variant;
        }

    } // namespace

    Result<rhi::GraphicsPipelineHandle> create_graphics_pipeline(
        rhi::Device&                 device,
        const shader::ShaderLibrary& library,
        const shader::PassId&        pass,
        const PipelineUse&           use
    ) noexcept {
        const auto variant = find_variant(library, pass, use.option_index);
        WG_TRY(variant.status());

        ScopedShader vertex(device);
        ScopedShader pixel(device);
        WG_TRY(vertex.create(library.get_shader_desc(*variant.value(), rhi::ShaderStage::Vertex)));
        if (library.has_stage(*variant.value(), rhi::ShaderStage::Pixel)) {
            WG_TRY(pixel.create(library.get_shader_desc(*variant.value(), rhi::ShaderStage::Pixel)));
        }

        rhi::ColorTargetDesc targets[rhi::MAX_COLOR_TARGETS];
        const auto           desc = library.make_pipeline_desc(
            {
                .variant       = variant.value(),
                .state         = use.state,
                .vertex_shader = vertex.get(),
                .mesh_shader   = {},
                .pixel_shader  = pixel.get(),
                .color_formats = use.color_formats,
                .depth_format  = use.depth_format,
            },
            targets
        );
        WG_TRY(desc.status());
        return device.create_pipeline(desc.value());
    }

    Result<rhi::ComputePipelineHandle> create_compute_pipeline(
        rhi::Device&                 device,
        const shader::ShaderLibrary& library,
        const shader::PassId&        pass,
        u32                          option_index
    ) noexcept {
        const auto variant = find_variant(library, pass, option_index);
        WG_TRY(variant.status());

        ScopedShader shader(device);
        WG_TRY(shader.create(library.get_shader_desc(*variant.value(), rhi::ShaderStage::Compute)));
        return device.create_pipeline(rhi::ComputePipelineDesc{.name = pass.pass, .shader = shader.get()});
    }

    PipelineCache::~PipelineCache() {
        for (ComputeEntry& entry : m_compute) {
            destroy_pipeline(m_device, entry.pipeline);
        }

        for (GraphicsEntry& entry : m_graphics) {
            destroy_pipeline(m_device, entry.pipeline);
        }
    }

    Status PipelineCache::get(
        const shader::PassId&       pass,
        rhi::ComputePipelineHandle& out_pipeline,
        u32                         option_index
    ) noexcept {
        if (m_library == nullptr) {
            return StatusCode::Ok;
        }

        const Key key{.shader = pass.shader, .pass = pass.pass, .state = {}, .option_index = option_index};
        for (const ComputeEntry& entry : m_compute) {
            if (entry.key == key) {
                out_pipeline = entry.pipeline;
                return StatusCode::Ok;
            }
        }

        WG_VERIFY(!m_compute.full(), "Too many engine pipelines");
        const auto pipeline = create_compute_pipeline(m_device, *m_library, pass, option_index);
        WG_TRY(pipeline.status());
        m_compute.push_back({.key = key, .pipeline = pipeline.value()});
        out_pipeline = pipeline.value();
        return StatusCode::Ok;
    }

    Status PipelineCache::get(
        const shader::PassId&        pass,
        const PipelineUse&           use,
        rhi::GraphicsPipelineHandle& out_pipeline
    ) noexcept {
        if (m_library == nullptr) {
            return StatusCode::Ok;
        }

        Key key{
            .shader       = pass.shader,
            .pass         = pass.pass,
            .state        = use.state,
            .option_index = use.option_index,
            .depth_format = use.depth_format,
        };
        std::ranges::copy(use.color_formats, key.color_formats);
        for (const GraphicsEntry& entry : m_graphics) {
            if (entry.key == key) {
                out_pipeline = entry.pipeline;
                return StatusCode::Ok;
            }
        }

        WG_VERIFY(!m_graphics.full(), "Too many engine pipelines");
        const auto pipeline = create_graphics_pipeline(m_device, *m_library, pass, use);
        WG_TRY(pipeline.status());
        m_graphics.push_back({.key = key, .pipeline = pipeline.value()});
        out_pipeline = pipeline.value();
        return StatusCode::Ok;
    }

} // namespace wmoge::render::detail
