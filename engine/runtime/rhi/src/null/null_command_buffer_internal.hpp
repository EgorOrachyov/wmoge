// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/command_buffer.hpp>

namespace wmoge::rhi {

    /** @brief Checks the recording rules and drops the commands. */
    class NullCommandBuffer final : public CommandBuffer {
    public:
        NullCommandBuffer(const backend::CommandResources& resources, QueueType queue) noexcept
            : m_checker(resources, queue) {}

        [[nodiscard]] backend::CommandChecker& get_checker() noexcept { return m_checker; }
        [[nodiscard]] const backend::CommandChecker& get_checker() const noexcept { return m_checker; }

        QueueType get_queue() const noexcept override { return m_checker.get_queue(); }
        void close() noexcept override { m_checker.close(); }

        using CommandBuffer::barrier;
        using CommandBuffer::set_root_constants;
        void barrier(Span<const Barrier> barriers) noexcept override { m_checker.barrier(barriers); }
        void begin_rendering(const RenderingDesc& desc) noexcept override { m_checker.begin_rendering(desc); }
        void end_rendering() noexcept override { m_checker.end_rendering(); }
        void bind_pipeline(GraphicsPipelineHandle pipeline) noexcept override { m_checker.bind_pipeline(pipeline); }
        void bind_pipeline(ComputePipelineHandle pipeline) noexcept override { m_checker.bind_pipeline(pipeline); }
        void bind_resources(u32 set, Span<const ResourceBinding> bindings) noexcept override {
            m_checker.bind_resources(set, bindings);
        }
        void set_root_constants(Span<const byte> constants) noexcept override {
            m_checker.set_root_constants(constants);
        }
        void set_viewport(const Viewport& viewport) noexcept override { m_checker.set_viewport(viewport); }
        void set_scissor(const ScissorRect&) noexcept override { m_checker.set_scissor(); }
        void bind_index_buffer(BufferHandle buffer, u64 offset, IndexFormat format) noexcept override {
            m_checker.bind_index_buffer(buffer, offset, format);
        }
        void draw(u32, u32, u32, u32) noexcept override { m_checker.draw(); }
        void draw_indexed(u32, u32, u32, i32, u32) noexcept override { m_checker.draw_indexed(); }
        void draw_indirect(const IndirectDrawDesc& desc) noexcept override { m_checker.draw_indirect(desc); }
        void draw_indexed_indirect(const IndirectDrawDesc& desc) noexcept override {
            m_checker.draw_indexed_indirect(desc);
        }
        void draw_mesh(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override {
            m_checker.draw_mesh(group_count_x, group_count_y, group_count_z);
        }
        void draw_mesh_indirect(const IndirectDrawDesc& desc) noexcept override { m_checker.draw_mesh_indirect(desc); }
        void dispatch(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override {
            m_checker.dispatch(group_count_x, group_count_y, group_count_z);
        }
        void dispatch_indirect(BufferHandle arguments, u64 offset) noexcept override {
            m_checker.dispatch_indirect(arguments, offset);
        }
        void copy_buffer(const BufferCopy& copy) noexcept override { m_checker.copy_buffer(copy); }
        void copy_buffer_to_texture(const BufferTextureCopy& copy) noexcept override {
            m_checker.copy_buffer_to_texture(copy);
        }
        void copy_texture_to_buffer(const BufferTextureCopy& copy) noexcept override {
            m_checker.copy_texture_to_buffer(copy);
        }
        void copy_texture(const TextureCopy& copy) noexcept override { m_checker.copy_texture(copy); }
        void fill_buffer(BufferHandle buffer, u64 offset, u64 size, u32) noexcept override {
            m_checker.fill_buffer(buffer, offset, size);
        }
        void begin_region(StringView) noexcept override { m_checker.begin_region(); }
        void end_region() noexcept override { m_checker.end_region(); }

    private:
        backend::CommandChecker m_checker;
    };

} // namespace wmoge::rhi
