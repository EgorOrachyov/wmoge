// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_binding_internal.hpp"
#include "vulkan_command_buffer_internal.hpp"
#include "vulkan_context_internal.hpp"
#include "vulkan_gpu_profiler_internal.hpp"
#include "vulkan_native_internal.hpp"
#include "vulkan_resources_internal.hpp"
#include "vulkan_retire_queue_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/backend/resource_pool.hpp>
#include <wmoge/rhi/device.hpp>

#include <array>
#include <atomic>
#include <mutex>
#include <thread>

namespace wmoge::rhi_vulkan {

    /** @brief The Vulkan backend. */
    class VulkanDevice final : public rhi::Device, public rhi::backend::CommandResources {
    public:
        explicit VulkanDevice(MemoryDomainId memory_domain = 0) noexcept;
        ~VulkanDevice() override;

        Status initialize(const rhi::DeviceDesc& desc) noexcept;
        void shutdown() noexcept;

        const rhi::DeviceCaps& get_caps() const noexcept override { return m_context.get_caps(); }
        bool supports_format(rhi::Format format, Flags<rhi::TextureUsage> usage) const noexcept override;
        bool is_lost() const noexcept override { return m_context.is_lost(); }
        rhi::MemoryStats get_memory_stats() const noexcept override;
        rhi::DeviceStats get_stats() const noexcept override;

        Result<rhi::BufferHandle> create_buffer(const rhi::BufferDesc& desc) noexcept override;
        Result<rhi::TextureHandle> create_texture(const rhi::TextureDesc& desc) noexcept override;
        Result<rhi::TextureViewHandle> create_view(const rhi::TextureViewDesc& desc) noexcept override;
        Result<rhi::SamplerHandle> create_sampler(const rhi::SamplerDesc& desc) noexcept override;
        Result<rhi::ShaderHandle> create_shader(const rhi::ShaderDesc& desc) noexcept override;
        Result<rhi::GraphicsPipelineHandle> create_pipeline(const rhi::GraphicsPipelineDesc& desc) noexcept override;
        Result<rhi::ComputePipelineHandle> create_pipeline(const rhi::ComputePipelineDesc& desc) noexcept override;

        void destroy(rhi::BufferHandle buffer) noexcept override;
        void destroy(rhi::TextureHandle texture) noexcept override;
        void destroy(rhi::TextureViewHandle view) noexcept override;
        void destroy(rhi::SamplerHandle sampler) noexcept override;
        void destroy(rhi::ShaderHandle shader) noexcept override;
        void destroy(rhi::GraphicsPipelineHandle pipeline) noexcept override;
        void destroy(rhi::ComputePipelineHandle pipeline) noexcept override;

        using Device::get_shader_index;
        rhi::TextureViewHandle get_default_view(rhi::TextureHandle texture) const noexcept override;
        rhi::TextureIndex get_shader_index(rhi::TextureViewHandle view) const noexcept override;
        rhi::SamplerIndex get_shader_index(rhi::SamplerHandle sampler) const noexcept override;
        Span<byte> get_mapped_data(rhi::BufferHandle buffer) const noexcept override;
        Result<usize> read_pipeline_cache(Span<byte> buffer) noexcept override;

        Status begin_frame() noexcept override;
        void end_frame() noexcept override;
        Status wait_idle() noexcept override;
        Result<rhi::FrameData> allocate_frame_data(u64 size, u64 alignment) noexcept override;

        rhi::CommandBuffer& acquire_command_buffer(rhi::QueueType queue, u32 recording_slot) noexcept override;
        void discard(rhi::CommandBuffer& command_buffer) noexcept override;
        Result<rhi::SubmitPoint> submit(const rhi::SubmitDesc& desc) noexcept override;
        bool is_complete(rhi::SubmitPoint point) const noexcept override;
        Status notify(rhi::SubmitPoint point, rhi::CompletionQueue& queue, u64 user_data) noexcept override;

        Result<rhi::SwapchainHandle> create_swapchain(const rhi::SwapchainDesc& desc) noexcept override;
        void destroy(rhi::SwapchainHandle swapchain) noexcept override;
        Status resize(rhi::SwapchainHandle swapchain, u32 width, u32 height) noexcept override;
        rhi::SwapchainInfo get_swapchain_info(rhi::SwapchainHandle swapchain) const noexcept override;
        Result<rhi::SwapchainImage> acquire(rhi::SwapchainHandle swapchain) noexcept override;
        Status present(Span<const rhi::SwapchainHandle> swapchains) noexcept override;

        rhi::backend::BufferInfo get_info(rhi::BufferHandle buffer) const noexcept override;
        rhi::backend::TextureInfo get_info(rhi::TextureHandle texture) const noexcept override;
        rhi::backend::TextureViewInfo get_info(rhi::TextureViewHandle view) const noexcept override;
        rhi::backend::PipelineInfo get_info(rhi::GraphicsPipelineHandle pipeline) const noexcept override;
        rhi::backend::PipelineInfo get_info(rhi::ComputePipelineHandle pipeline) const noexcept override;
        void verify(rhi::SamplerHandle sampler) const noexcept override;

        /**
         * Lookups for recording take no lock. The storage of the pools never moves, and creating or destroying other
         * resources only touches other slots. Using a resource while it is destroyed is an error of the caller.
         */
        [[nodiscard]] const VulkanBuffer& get(rhi::BufferHandle buffer) const noexcept {
            return m_buffers->get(buffer);
        }
        [[nodiscard]] const VulkanTexture& get(rhi::TextureHandle texture) const noexcept {
            return m_textures->get(texture);
        }
        [[nodiscard]] const VulkanTextureView& get(rhi::TextureViewHandle view) const noexcept {
            return m_views->get(view);
        }
        [[nodiscard]] const VulkanSampler& get(rhi::SamplerHandle sampler) const noexcept {
            return m_samplers->get(sampler);
        }
        [[nodiscard]] const VulkanPipeline& get(rhi::GraphicsPipelineHandle pipeline) const noexcept {
            return m_graphics_pipelines->get(pipeline);
        }
        [[nodiscard]] const VulkanPipeline& get(rhi::ComputePipelineHandle pipeline) const noexcept {
            return m_compute_pipelines->get(pipeline);
        }

        [[nodiscard]] VulkanContext& get_context() noexcept { return m_context; }
        [[nodiscard]] VulkanGpuProfiler& get_profiler() noexcept { return m_profiler; }
        [[nodiscard]] VkDescriptorSet get_bindless_set() const noexcept { return m_bindless.get_set(); }
        [[nodiscard]] VkPipelineLayout get_base_layout() const noexcept { return m_layouts.get_base_layout(); }

    private:
        struct Notification {
            rhi::CompletionQueue* queue = nullptr;
            rhi::Completion       completion;
        };

        struct RetiredBuffer {
            VkBuffer        handle     = VK_NULL_HANDLE;
            VmaAllocation   allocation = VK_NULL_HANDLE;
            u64             charge     = 0;
            rhi::MemoryKind memory{};
        };

        struct RetiredTexture {
            VkImage       handle     = VK_NULL_HANDLE;
            VmaAllocation allocation = VK_NULL_HANDLE;
            u64           charge     = 0;
        };

        struct RetiredView {
            NativeViews native;
            u32         sampled_index = 0;
        };

        struct RetiredSampler {
            VkSampler handle = VK_NULL_HANDLE;
            u32       index  = 0;
        };

        Status initialize_pools(const rhi::DeviceDesc& desc) noexcept;
        Status initialize_command_buffers(const rhi::DeviceDesc& desc) noexcept;
        Status initialize_frames(const rhi::DeviceDesc& desc) noexcept;
        Status initialize_pipeline_cache(Span<const byte> data) noexcept;
        void read_format_features() noexcept;
        void release_resources() noexcept;
        void report_leaks() noexcept;

        [[nodiscard]] bool try_charge(rhi::MemoryKind memory, u64 size) noexcept;
        void refund(rhi::MemoryKind memory, u64 size) noexcept;

        /** @brief Whether the GPU supports this combination of format, type, usage and size. */
        Status check_image(const VkImageCreateInfo& info, StringView name) noexcept;
        Status create_native_texture(const rhi::TextureDesc& desc, VulkanTexture& texture) noexcept;
        Status create_native_views(
            const VulkanTexture&     texture,
            rhi::TextureType         type,
            const rhi::TextureRange& range,
            StringView               name,
            NativeViews&             views
        ) noexcept;
        void destroy_native(const NativeViews& views) noexcept;

        /** @brief Register a texture with its default view. Requires the lock and free slots. */
        rhi::TextureHandle add_texture(const VulkanTexture& texture, const NativeViews& views) noexcept;
        rhi::TextureViewHandle
        add_view(rhi::TextureHandle texture, const rhi::TextureRange& range, const NativeViews& views) noexcept;
        [[nodiscard]] bool has_view_space(Flags<rhi::TextureUsage> usage) const noexcept;
        void release_retired(u64 finished_frame) noexcept;

        Status check_shader(const rhi::ShaderDesc& desc) noexcept;
        Result<VkShaderModule> create_shader_module(const rhi::ShaderDesc& desc) noexcept;
        Status check_pipeline(const rhi::GraphicsPipelineDesc& desc) noexcept;

        Status create_semaphore(VkSemaphore& semaphore, const void* next = nullptr) noexcept;

        Status create_surface(VulkanSwapchain& swapchain) noexcept;

        /** @brief Like VulkanContext::check, but a lost surface marks the swapchain, so that a resize replaces it. */
        Status check_surface(VulkanSwapchain& swapchain, VkResult result, StringView operation) noexcept;

        /** @brief Wait until the GPU no longer uses the images and nothing waits for the acquire semaphore. */
        Status wait_for_swapchain(VulkanSwapchain& swapchain) noexcept;

        /** @brief Replace the images. Requires that the GPU no longer uses the current ones. */
        Status create_images(VulkanSwapchain& swapchain, u32 width, u32 height) noexcept;
        Status add_images(VulkanSwapchain& swapchain, Flags<rhi::TextureUsage> usage) noexcept;
        void remove_images(VulkanSwapchain& swapchain) noexcept;

        /** @brief Requires the lock and an idle queue. */
        void destroy_surface(VulkanSwapchain& swapchain) noexcept;
        void destroy_native(VulkanSwapchain& swapchain) noexcept;

        Status wait_for_frame(u32 frame_slot) noexcept;
        void publish_notifications() noexcept;
        void complete_stats() noexcept;
        [[nodiscard]] bool is_main_thread() const noexcept { return std::this_thread::get_id() == m_main_thread; }

    private:
        using SubmitValues = std::array<u64, QUEUE_COUNT>;

        SystemAllocator      m_allocator;
        VulkanContext        m_context{m_allocator};
        VulkanBindlessTables m_bindless{m_context, m_allocator};
        VulkanLayoutCache    m_layouts{m_context, m_allocator};
        VulkanGpuProfiler    m_profiler{m_context, m_allocator};
        VkPipelineCache      m_pipeline_cache = VK_NULL_HANDLE;
        std::thread::id      m_main_thread;
        std::atomic<bool>    m_is_in_frame{false};
        bool                 m_is_initialized     = false;
        bool                 m_needs_presentation = false;
        u32                  m_frames_in_flight   = 0;

        std::array<VkFormatFeatureFlags, static_cast<usize>(rhi::Format::Count)> m_format_features{};

        std::array<VkSemaphore, QUEUE_COUNT>              m_timelines{};
        std::array<std::atomic<u64>, QUEUE_COUNT>         m_submitted{};
        mutable std::array<std::atomic<u64>, QUEUE_COUNT> m_completed{};
        std::array<SubmitValues, MAX_FRAMES_IN_FLIGHT>    m_frame_values{}; ///< Last submissions per frame slot.
        u32                                               m_frame_slot = 0;
        bool             m_has_failed_submission = false; ///< In the current frame. Used like m_frame_stats.
        rhi::DeviceStats m_frame_stats; ///< Current frame. Used by the submitting thread, then by end_frame.

        // Only used by the submitting thread.
        Array<VkCommandBufferSubmitInfo> m_command_infos;
        Array<VkSemaphoreSubmitInfo>     m_wait_infos;
        Array<VkSemaphoreSubmitInfo>     m_signal_infos;
        Array<VkSemaphore>               m_present_semaphores;
        Array<VkSwapchainKHR>            m_present_swapchains;
        Array<u32>                       m_present_indices;
        Array<VkResult>                  m_present_results;
        Array<VulkanSwapchain*>          m_presented;

        rhi::BufferHandle m_frame_buffer;
        Span<byte>        m_frame_data;
        u64               m_frame_capacity = 0;
        std::atomic<u64>  m_frame_used{0};

        mutable std::mutex                                      m_mutex; ///< Protects everything below.
        u64                                                     m_frame_number  = 0;
        u64                                                     m_budget_limit  = 0; ///< From the descriptor.
        u64                                                     m_memory_budget = 0; ///< Also limited by the driver.
        std::array<u64, 3>                                      m_memory_used{};
        rhi::backend::ResourcePool<VulkanBuffer, rhi::Buffer>   m_buffers;
        rhi::backend::ResourcePool<VulkanTexture, rhi::Texture> m_textures;
        rhi::backend::ResourcePool<VulkanTextureView, rhi::TextureView>   m_views;
        rhi::backend::ResourcePool<VulkanSampler, rhi::Sampler>           m_samplers;
        rhi::backend::ResourcePool<VulkanShader, rhi::Shader>             m_shaders;
        rhi::backend::ResourcePool<VulkanPipeline, rhi::GraphicsPipeline> m_graphics_pipelines;
        rhi::backend::ResourcePool<VulkanPipeline, rhi::ComputePipeline>  m_compute_pipelines;
        rhi::backend::ResourcePool<VulkanSwapchain, rhi::Swapchain>       m_swapchains;
        VulkanRetireQueue<RetiredBuffer>                                  m_retired_buffers;
        VulkanRetireQueue<RetiredTexture>                                 m_retired_textures;
        VulkanRetireQueue<RetiredView>                                    m_retired_views;
        VulkanRetireQueue<RetiredSampler>                                 m_retired_samplers;
        VulkanRetireQueue<VkPipeline>                                     m_retired_graphics_pipelines;
        VulkanRetireQueue<VkPipeline>                                     m_retired_compute_pipelines;
        Array<Notification>                                               m_notifications;
        Array<Notification>                                               m_publishing; ///< Only used while publishing.
        rhi::DeviceStats                                                  m_stats;      ///< Last completed frame.

        // One list per recording slot and queue type. Each slot uses its own entries, so they need no lock.
        VulkanCommandBuffer*   m_command_buffers          = nullptr;
        u32                    m_command_buffer_count     = 0;
        u32                    m_command_buffers_per_list = 0;
        u32                    m_recording_slots          = 0;
        Array<VkCommandPool>   m_command_pools;                 ///< Per frame slot and list.
        Array<VkCommandBuffer> m_native_buffers;                ///< Per frame slot, list and position.
        Array<u32>             m_command_buffers_used;          ///< Per frame slot and list.
        VulkanSetAllocator*    m_set_allocators      = nullptr; ///< Per frame slot and recording slot.
        u32                    m_set_allocator_count = 0;
    };

} // namespace wmoge::rhi_vulkan
