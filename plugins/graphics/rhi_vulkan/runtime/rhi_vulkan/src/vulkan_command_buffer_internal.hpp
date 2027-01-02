// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_binding_internal.hpp"
#include "vulkan_gpu_profiler_internal.hpp"
#include "vulkan_native_internal.hpp"
#include "vulkan_resources_internal.hpp"

#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/command_buffer.hpp>

namespace wmoge::rhi_vulkan {

    class VulkanDevice;

    /** @brief Checks the recording rules and records native commands. */
    class VulkanCommandBuffer final : public rhi::CommandBuffer {
    public:
        VulkanCommandBuffer(VulkanDevice& device, rhi::QueueType queue) noexcept;

        /** @brief The native command buffer and the sets belong to the current frame. */
        void begin(VkCommandBuffer native, VulkanSetAllocator& sets) noexcept;

        [[nodiscard]] rhi::backend::CommandChecker& get_checker() noexcept { return m_checker; }
        [[nodiscard]] const rhi::backend::CommandChecker& get_checker() const noexcept { return m_checker; }
        [[nodiscard]] VkCommandBuffer get_native() const noexcept { return m_native; }
        [[nodiscard]] const VulkanGpuProfiler::RegionList& get_regions() const noexcept { return m_regions; }

        /** @brief First native failure while recording. The commands must then not be submitted. */
        [[nodiscard]] Status get_status() const noexcept { return m_status; }

        rhi::QueueType get_queue() const noexcept override { return m_checker.get_queue(); }
        void close() noexcept override;

        using CommandBuffer::barrier;
        using CommandBuffer::set_root_constants;
        void barrier(Span<const rhi::Barrier> barriers) noexcept override;
        void begin_rendering(const rhi::RenderingDesc& desc) noexcept override;
        void end_rendering() noexcept override;
        void bind_pipeline(rhi::GraphicsPipelineHandle pipeline) noexcept override;
        void bind_pipeline(rhi::ComputePipelineHandle pipeline) noexcept override;
        void bind_resources(u32 set, Span<const rhi::ResourceBinding> bindings) noexcept override;
        void set_root_constants(Span<const byte> constants) noexcept override;
        void set_viewport(const rhi::Viewport& viewport) noexcept override;
        void set_scissor(const rhi::ScissorRect& scissor) noexcept override;
        void bind_index_buffer(rhi::BufferHandle buffer, u64 offset, rhi::IndexFormat format) noexcept override;
        void draw(u32 vertex_count, u32 instance_count, u32 first_vertex, u32 first_instance) noexcept override;
        void draw_indexed(
            u32 index_count,
            u32 instance_count,
            u32 first_index,
            i32 vertex_offset,
            u32 first_instance
        ) noexcept override;
        void draw_indirect(const rhi::IndirectDrawDesc& desc) noexcept override;
        void draw_indexed_indirect(const rhi::IndirectDrawDesc& desc) noexcept override;
        void draw_mesh(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override;
        void draw_mesh_indirect(const rhi::IndirectDrawDesc& desc) noexcept override;
        void dispatch(u32 group_count_x, u32 group_count_y, u32 group_count_z) noexcept override;
        void dispatch_indirect(rhi::BufferHandle arguments, u64 offset) noexcept override;
        void copy_buffer(const rhi::BufferCopy& copy) noexcept override;
        void copy_buffer_to_texture(const rhi::BufferTextureCopy& copy) noexcept override;
        void copy_texture_to_buffer(const rhi::BufferTextureCopy& copy) noexcept override;
        void copy_texture(const rhi::TextureCopy& copy) noexcept override;
        void fill_buffer(rhi::BufferHandle buffer, u64 offset, u64 size, u32 value) noexcept override;
        void begin_region(StringView name) noexcept override;
        void end_region() noexcept override;

    private:
        /** @brief Run after the checks, because they also apply while the native command buffer is unusable. */
        [[nodiscard]] bool can_record(bool is_accepted) const noexcept { return is_accepted && m_status.is_ok(); }

        /** @brief Native handle of a buffer that a command writes. Remembers whether the CPU reads it later. */
        [[nodiscard]] VkBuffer get_written_buffer(rhi::BufferHandle buffer) noexcept;

        /** @brief Waiting for a submission does not make its writes visible to the CPU without this barrier. */
        void make_visible_to_host() noexcept;

        void set_pipeline(const VulkanPipeline& pipeline, VkPipelineBindPoint bind_point) noexcept;

    private:
        VulkanDevice&                 m_device;
        VulkanContext&                m_context;
        const VolkDeviceTable&        m_table;
        rhi::backend::CommandChecker  m_checker;
        VkCommandBuffer               m_native = VK_NULL_HANDLE;
        VulkanSetAllocator*           m_sets   = nullptr;
        Status                        m_status;
        NativeLayout                  m_layout; ///< Of the bound pipeline.
        VkPipelineBindPoint           m_bind_point = VK_PIPELINE_BIND_POINT_GRAPHICS;
        VulkanGpuProfiler::RegionList m_regions;
        bool                          m_writes_readback = false; ///< Writes a buffer that the CPU reads.
    };

} // namespace wmoge::rhi_vulkan
