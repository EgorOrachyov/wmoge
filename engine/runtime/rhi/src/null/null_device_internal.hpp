// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "null/null_command_buffer_internal.hpp"
#include "null/null_resources_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/backend/index_table.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/null_device.hpp>

#include <array>
#include <atomic>
#include <mutex>
#include <thread>

namespace wmoge::rhi {

    using backend::BufferInfo;
    using backend::TextureInfo;
    using backend::TextureViewInfo;

    /** @brief Checks all use of the API and completes submitted work immediately. */
    class NullDevice final : public Device, public backend::CommandResources {
    public:
        explicit NullDevice(MemoryDomainId memory_domain = 0) noexcept;
        ~NullDevice() override;

        Status initialize(const NullDeviceDesc& desc) noexcept;
        void shutdown() noexcept;

        const DeviceCaps& get_caps() const noexcept override { return m_caps; }
        bool supports_format(Format format, Flags<TextureUsage> usage) const noexcept override;
        bool is_lost() const noexcept override { return m_is_lost.load(std::memory_order_acquire); }
        MemoryStats get_memory_stats() const noexcept override;
        DeviceStats get_stats() const noexcept override;
        Span<const RegionTime> get_region_times() const noexcept override { return {}; }

        Result<BufferHandle> create_buffer(const BufferDesc& desc) noexcept override;
        Result<TextureHandle> create_texture(const TextureDesc& desc) noexcept override;
        Result<TextureViewHandle> create_view(const TextureViewDesc& desc) noexcept override;
        Result<SamplerHandle> create_sampler(const SamplerDesc& desc) noexcept override;
        Result<ShaderHandle> create_shader(const ShaderDesc& desc) noexcept override;
        Result<GraphicsPipelineHandle> create_pipeline(const GraphicsPipelineDesc& desc) noexcept override;
        Result<ComputePipelineHandle> create_pipeline(const ComputePipelineDesc& desc) noexcept override;

        void destroy(BufferHandle buffer) noexcept override;
        void destroy(TextureHandle texture) noexcept override;
        void destroy(TextureViewHandle view) noexcept override;
        void destroy(SamplerHandle sampler) noexcept override;
        void destroy(ShaderHandle shader) noexcept override;
        void destroy(GraphicsPipelineHandle pipeline) noexcept override;
        void destroy(ComputePipelineHandle pipeline) noexcept override;

        using Device::get_shader_index;
        TextureDesc get_desc(TextureHandle texture) const noexcept override { return get_info(texture).desc; }
        TextureViewHandle get_default_view(TextureHandle texture) const noexcept override;
        TextureIndex get_shader_index(TextureViewHandle view) const noexcept override;
        SamplerIndex get_shader_index(SamplerHandle sampler) const noexcept override;
        Span<byte> get_mapped_data(BufferHandle buffer) const noexcept override;
        Result<usize> read_pipeline_cache(Span<byte> buffer) noexcept override;

        Status begin_frame() noexcept override;
        void end_frame() noexcept override;
        Status wait_idle() noexcept override;
        Result<FrameData> allocate_frame_data(u64 size, u64 alignment) noexcept override;

        CommandBuffer& acquire_command_buffer(QueueType queue, u32 recording_slot) noexcept override;
        void discard(CommandBuffer& command_buffer) noexcept override;
        Result<SubmitPoint> submit(const SubmitDesc& desc) noexcept override;
        bool is_complete(SubmitPoint point) const noexcept override;
        Status notify(SubmitPoint point, CompletionQueue& queue, u64 user_data) noexcept override;

        Result<SwapchainHandle> create_swapchain(const SwapchainDesc& desc) noexcept override;
        void destroy(SwapchainHandle swapchain) noexcept override;
        Status resize(SwapchainHandle swapchain, u32 width, u32 height) noexcept override;
        SwapchainInfo get_swapchain_info(SwapchainHandle swapchain) const noexcept override;
        Result<SwapchainImage> acquire(SwapchainHandle swapchain) noexcept override;
        Status present(Span<const SwapchainHandle> swapchains) noexcept override;

        BufferInfo get_info(BufferHandle buffer) const noexcept override;
        TextureInfo get_info(TextureHandle texture) const noexcept override;
        TextureViewInfo get_info(TextureViewHandle view) const noexcept override;
        PipelineInfo get_info(GraphicsPipelineHandle pipeline) const noexcept override;
        PipelineInfo get_info(ComputePipelineHandle pipeline) const noexcept override;
        void verify(SamplerHandle sampler) const noexcept override;

    private:
        struct Notification {
            CompletionQueue* queue = nullptr;
            Completion       completion;
        };

        struct RetiredBuffer {
            byte*      data = nullptr;
            u64        size = 0;
            MemoryKind memory{};
        };

        Status initialize_pools(const DeviceDesc& desc) noexcept;
        Status initialize_command_buffers(const DeviceDesc& desc) noexcept;
        void report_leaks() noexcept;

        [[nodiscard]] bool has_memory(u64 size) const noexcept;
        void charge(MemoryKind memory, u64 size) noexcept { m_memory_used[static_cast<usize>(memory)] += size; }
        void refund(MemoryKind memory, u64 size) noexcept { m_memory_used[static_cast<usize>(memory)] -= size; }

        Result<TextureHandle> add_image(DebugName name, const SwapchainInfo& info) noexcept;
        Result<TextureHandle> add_texture(const TextureDesc& desc, bool is_swapchain) noexcept;
        TextureViewHandle add_view(TextureHandle texture, const TextureViewDesc& desc) noexcept;
        void remove_texture(TextureHandle texture) noexcept;
        void release_retired() noexcept;

        void complete_stats() noexcept;
        void lose() noexcept;
        void publish_notifications() noexcept;
        [[nodiscard]] bool is_main_thread() const noexcept { return std::this_thread::get_id() == m_main_thread; }

    private:
        SystemAllocator                 m_allocator;
        DeviceCaps                      m_caps;
        std::thread::id                 m_main_thread;
        std::atomic<bool>               m_is_lost{false};
        std::atomic<bool>               m_is_in_frame{false};
        bool                            m_is_initialized     = false;
        bool                            m_needs_presentation = false;
        u64                             m_lost_submission    = 0;
        u64                             m_submission_count   = 0;
        u64                             m_memory_budget      = 0;
        std::array<std::atomic<u64>, 3> m_timelines{};
        DeviceStats m_frame_stats; ///< Current frame. Used by the submitting thread, then by end_frame.

        mutable std::mutex                          m_mutex; ///< Protects everything below.
        std::array<u64, 3>                          m_memory_used{};
        BoundedPool<NullBuffer, Buffer>             m_buffers;
        BoundedPool<NullTexture, Texture>           m_textures;
        BoundedPool<NullTextureView, TextureView>   m_views;
        BoundedPool<NullSampler, Sampler>           m_samplers;
        BoundedPool<NullShader, Shader>             m_shaders;
        BoundedPool<NullPipeline, GraphicsPipeline> m_graphics_pipelines;
        BoundedPool<NullPipeline, ComputePipeline>  m_compute_pipelines;
        BoundedPool<NullSwapchain, Swapchain>       m_swapchains;
        backend::IndexTable                         m_sampled_table;
        backend::IndexTable                         m_sampler_table;
        Array<RetiredBuffer>                        m_retired_buffers;
        Array<u64>                                  m_retired_textures; ///< Sizes in bytes.
        Array<u32>                                  m_retired_views; ///< Table slots, zero without the Sampled usage.
        Array<u32>                                  m_retired_samplers; ///< Table slots.
        Array<Notification>                         m_notifications;
        Array<Notification>                         m_publishing; ///< Only used while publishing.

        BufferHandle m_frame_buffer;
        Span<byte>   m_frame_data;
        u64          m_frame_used = 0;
        DeviceStats  m_stats; ///< Last completed frame.

        // Each recording slot uses its own entries, so they need no lock.
        NullCommandBuffer* m_command_buffers          = nullptr;
        u32                m_command_buffer_count     = 0;
        u32                m_command_buffers_per_list = 0;
        u32                m_recording_slots          = 0;
        Array<u32>         m_command_buffers_used;
    };

} // namespace wmoge::rhi
