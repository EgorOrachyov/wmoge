// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "gpu_commands_internal.hpp"

#include <wmoge/core/try.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace wmoge::light_baking::detail {

    bool read_shader_file(const std::string& path, ShaderFile& out_file) {
        std::ifstream file(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
        if (!file) {
            return false;
        }

        const std::string bytes{std::istreambuf_iterator<char>(file), {}};
        out_file.size = bytes.size();
        out_file.words.assign((bytes.size() + sizeof(u64) - 1) / sizeof(u64), 0);
        std::memcpy(out_file.words.data(), bytes.data(), bytes.size());
        return !bytes.empty();
    }

    Result<rhi::ComputePipelineHandle>
    create_pipeline(rhi::Device& device, const shader::ShaderLibrary& library, const shader::PassId& pass) {
        const auto found = library.find_pass(pass);
        WG_TRY(found.status());
        const shader::format::Variant* const variant = library.find_variant(*found.value());
        if (variant == nullptr) {
            return StatusCode::NotFound;
        }

        const auto shader = device.create_shader(library.get_shader_desc(*variant, rhi::ShaderStage::Compute));
        WG_TRY(shader.status());
        const auto pipeline =
            device.create_pipeline(rhi::ComputePipelineDesc{.name = pass.shader, .shader = shader.value()});
        device.destroy(shader.value());
        return pipeline;
    }

    Result<rhi::BufferHandle> create_filled_buffer(rhi::Device& device, StringView name, Span<const byte> data) {
        const auto staging = device.create_buffer({
            .name   = "light baking staging",
            .size   = data.size(),
            .usage  = rhi::BufferUsage::CopySource,
            .memory = rhi::MemoryKind::Upload,
        });
        WG_TRY(staging.status());
        std::memcpy(device.get_mapped_data(staging.value()).data(), data.data(), data.size());

        const auto buffer = device.create_buffer({
            .name  = name,
            .size  = data.size(),
            .usage = rhi::BufferUsage::ShaderRead | rhi::BufferUsage::CopyDestination,
        });
        Status     status = buffer.status();
        if (status) {
            status = run_commands(device, [&](rhi::CommandBuffer& commands) {
                commands.copy_buffer({.source = staging.value(), .destination = buffer.value(), .size = data.size()});
                commands.barrier(
                    rhi::Barrier{
                        .buffer       = buffer.value(),
                        .before       = rhi::ResourceState::CopyDestination,
                        .after        = rhi::ResourceState::ShaderRead,
                        .after_stages = rhi::ShaderStage::Compute,
                    }
                );
            });
        }

        device.destroy(staging.value());
        if (!status) {
            if (buffer) {
                device.destroy(buffer.value());
            }

            return status;
        }

        return buffer;
    }

} // namespace wmoge::light_baking::detail
