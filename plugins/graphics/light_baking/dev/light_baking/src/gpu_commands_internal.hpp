// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/shader/shader_library.hpp>

#include <string>
#include <vector>

namespace wmoge::light_baking::detail {

    /** @brief Library `.wgshaders` with the alignment that the engine needs. */
    struct ShaderFile {
        std::vector<u64> words{};
        usize            size = 0;

        [[nodiscard]] Span<const byte> get_bytes() const { return std::as_bytes(Span<const u64>(words)).first(size); }
    };

    /** @brief Return false if the file does not exist or is empty. */
    [[nodiscard]] bool read_shader_file(const std::string& path, ShaderFile& out_file);

    [[nodiscard]] Result<rhi::ComputePipelineHandle>
    create_pipeline(rhi::Device& device, const shader::ShaderLibrary& library, const shader::PassId& pass);

    /** @brief Record the commands of a whole frame, then wait until the GPU has finished them. */
    template<typename Record>
    Status run_commands(rhi::Device& device, Record&& record) {
        if (const Status status = device.begin_frame(); !status) {
            return status;
        }

        rhi::CommandBuffer* commands = &device.acquire_command_buffer(rhi::QueueType::Graphics, 0);
        record(*commands);
        commands->close();
        const Status status =
            device.submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}).status();
        device.end_frame();
        const Status idle = device.wait_idle();
        return status ? idle : status;
    }

    /** @brief Create a buffer that shaders read, and fill it. */
    [[nodiscard]] Result<rhi::BufferHandle>
    create_filled_buffer(rhi::Device& device, StringView name, Span<const byte> data);

} // namespace wmoge::light_baking::detail
