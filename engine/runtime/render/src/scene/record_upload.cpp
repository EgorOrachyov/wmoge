// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "record_upload_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/scene_update_cs.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace update_shader = shaders::scene_update_cs;

        constexpr u32 GROUP_SIZE      = 64;
        constexpr u32 MAX_GROUP_COUNT = 65'535; ///< Of one dispatch on every GPU.

        constexpr Flags<rhi::ShaderStage> ALL_STAGES =
            rhi::ShaderStage::Vertex | rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;

    } // namespace

    Status
    PersistentBuffer::create(rhi::Device& device, StringView name, u64 size, Flags<rhi::BufferUsage> usage) noexcept {
        const auto buffer = device.create_buffer({
            .name  = name,
            .size  = size,
            .usage = usage | rhi::BufferUsage::ShaderRead | rhi::BufferUsage::ShaderWrite
                     | rhi::BufferUsage::CopyDestination,
        });
        WG_TRY(buffer.status());
        handle = buffer.value();
        is_new = true;
        state  = usage.has(rhi::BufferUsage::Index) ? rhi::ResourceState::IndexBuffer : rhi::ResourceState::ShaderRead;
        return StatusCode::Ok;
    }

    void PersistentBuffer::destroy(rhi::Device& device) noexcept {
        if (handle) {
            device.destroy(handle);
            handle = {};
        }
    }

    void PersistentBuffer::import(rdg::RenderGraph& graph, StringView name) noexcept {
        const auto stages = state == rhi::ResourceState::ShaderRead ? ALL_STAGES : Flags<rhi::ShaderStage>();
        ref               = graph.import_buffer(
            name,
            handle,
            {
                .before        = is_new ? rhi::ResourceState::Undefined : state,
                .after         = state,
                .before_stages = is_new ? Flags<rhi::ShaderStage>() : stages,
                .after_stages  = stages,
            }
        );
        if (is_new) {
            is_new = false;
            graph.add_pass(
                "clear scene buffer",
                [&](rdg::PassBuilder& pass) {
                    pass.copy_destination(ref);
                    pass.keep();
                },
                [target = ref](rdg::PassContext& context) {
                    context.get_command_buffer().fill_buffer(context.get_buffer(target), 0, rhi::WHOLE_SIZE, 0);
                }
            );
        }
    }

    Status RecordUpload::initialize(rhi::Device& device, u32 capacity, u32 size) noexcept {
        WG_VERIFY(capacity > 0 && size > 0 && size % 4 == 0);
        const u64  first_source = (u64{capacity} * sizeof(u32) + 15) / 16 * 16;
        const auto memory       = device.allocate_frame_data(first_source + u64{capacity} * size);
        WG_TRY(memory.status());
        m_memory       = memory.value();
        m_first_source = static_cast<u32>(first_source);
        m_capacity     = capacity;
        m_count        = 0;
        m_size         = size;
        return StatusCode::Ok;
    }

    Span<byte> RecordUpload::add(u32 target) noexcept {
        WG_VERIFY(m_count < m_capacity);
        std::memcpy(m_memory.data.data() + u64{m_count} * sizeof(u32), &target, sizeof(u32));
        return m_memory.data.subspan(m_first_source + usize{m_count++} * m_size, m_size);
    }

    void RecordUpload::add_copy_pass(
        rdg::RenderGraph&      graph,
        rdg::GraphName         name,
        const UploadPipelines& pipelines,
        const Destination&     target
    ) const noexcept {
        add_pass(graph, name, pipelines.copy, target, m_size / 4, 0);
    }

    void RecordUpload::add_transform_pass(
        rdg::RenderGraph&      graph,
        const UploadPipelines& pipelines,
        const Destination&     target,
        u32                    frame
    ) const noexcept {
        add_pass(graph, "move instances", pipelines.transforms, target, 1, frame);
    }

    void RecordUpload::add_pass(
        rdg::RenderGraph&          graph,
        rdg::GraphName             name,
        rhi::ComputePipelineHandle pipeline,
        const Destination&         target,
        u32                        threads_per_record,
        u32                        frame
    ) const noexcept {
        if (m_count == 0 || !pipeline) {
            return;
        }

        const update_shader::Params params{
            .first_source = m_first_source,
            .first_target = 0,
            .count        = m_count,
            .stride       = target.stride,
            .offset       = target.offset,
            .size         = m_size,
            .frame        = frame,
        };
        const update_shader::Set2 resources{
            .source      = {.buffer = m_memory.buffer, .offset = m_memory.offset, .size = m_memory.data.size()},
            .destination = {.buffer = target.buffer.handle},
        };
        graph.add_pass(
            name,
            [&](rdg::PassBuilder& pass) { pass.write(target.buffer.ref, rhi::ShaderStage::Compute); },
            [=, count = m_count](rdg::PassContext& context) {
                const u32           max_records = MAX_GROUP_COUNT * GROUP_SIZE / threads_per_record;
                rhi::CommandBuffer& commands    = context.get_command_buffer();
                commands.bind_pipeline(pipeline);
                commands.bind_resources(2, resources.get_bindings());
                for (u32 first = 0; first < count; first += max_records) {
                    update_shader::Params part = params;
                    part.first_source += first * part.size;
                    part.first_target += first * static_cast<u32>(sizeof(u32));
                    part.count = std::min(count - first, max_records);
                    commands.set_root_constants(part);
                    commands.dispatch((part.count * threads_per_record + GROUP_SIZE - 1) / GROUP_SIZE);
                }
            }
        );
    }

} // namespace wmoge::render::detail
