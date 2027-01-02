// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/stats.hpp>
#include <wmoge/rhi/submission.hpp>
#include <wmoge/rhi/swapchain.hpp>

namespace wmoge::rhi {

    /** @brief Fixed limits of live resources, including destroyed ones that the GPU may still use. */
    struct ResourceLimits {
        u32 buffers            = 65'536;
        u32 textures           = 32'768;
        u32 texture_views      = 65'536; ///< Including one default view per texture.
        u32 sampled_textures   = 65'536; ///< Size of the bindless texture table.
        u32 samplers           = 1'024;  ///< Also the size of the bindless sampler table.
        u32 shaders            = 4'096;
        u32 graphics_pipelines = 4'096;
        u32 compute_pipelines  = 1'024;
        u32 swapchains         = 16;
    };

    /** @brief Startup configuration shared by all backends. Views are borrowed until initialization returns. */
    struct DeviceDesc {
        MemoryDomainId   memory_domain = 0;                     ///< Charged for all CPU memory, including the driver's.
        StringView       adapter_name;                          ///< Select a GPU by name. Empty selects the best one.
        bool             needs_presentation   = true;           ///< False allows running without a display.
        bool             enables_validation   = WG_BUILD_DEBUG; ///< Backend validation layers. Ignored in Shipping.
        u32              frames_in_flight     = 2;              ///< From 1 to 3.
        u32              recording_slot_count = 32;             ///< Threads that can record at once.
        u32              max_command_buffers  = 32;             ///< Per recording slot, queue type and frame.
        u32              max_notifications    = 1'024;          ///< Outstanding Device::notify calls.
        u64              memory_budget        = 0;              ///< GPU bytes. Zero applies only the driver's limit.
        u64              frame_data_size      = 16 * 1024 * 1024; ///< Bytes per frame.
        Span<const byte> pipeline_cache;                          ///< Earlier cache contents. Invalid data is ignored.
        ResourceLimits   limits;
    };

    enum class AdapterType : u8 {
        Discrete,
        Integrated,
        Virtual,
        Software,
        Null, ///< No GPU. Work completes immediately and has no effect.
    };

    /** @brief Properties of the selected GPU. */
    struct DeviceCaps {
        static constexpr usize MAX_ADAPTER_NAME_SIZE = 255;

        FixedString<MAX_ADAPTER_NAME_SIZE> adapter_name;
        AdapterType                        adapter_type = AdapterType::Null;
        Fingerprint                        driver_key{}; ///< Changes with the GPU and the driver. Zero without a GPU.
        bool                               has_compute_queue  = false; ///< Separate from Graphics.
        bool                               has_transfer_queue = false; ///< Separate from Graphics.
        bool has_mesh_shaders      = false; ///< Otherwise creating a mesh shader returns Unsupported.
        u32  max_texture_size_2d   = 0;
        u32  max_texture_size_3d   = 0;
        u32  max_texture_size_cube = 0;
        u32  max_texture_layers    = 0;
        u32  max_anisotropy        = 1;
        u32  max_dispatch_groups   = 0; ///< Along each axis.
        u32  max_mesh_groups       = 0; ///< Along each axis and per draw in total.
        u32  max_draw_count        = 0; ///< Per indirect call.
        u64  max_buffer_size       = 0;
        u64  max_buffer_range      = 0; ///< Bytes of one buffer binding.
    };

    /** @brief Memory for data written once per frame. Valid until the GPU has finished the frame. */
    struct FrameData {
        Span<byte>   data;       ///< Mapped. Write in order and never read.
        BufferHandle buffer;     ///< Owned by the device. Allows shader reads, index, indirect argument and copy use.
        u32          offset = 0; ///< Bytes from the start of the buffer.
    };

    /** @brief Work for one queue, executed in the given order. */
    struct SubmitDesc {
        QueueType                   queue = QueueType::Graphics;
        Span<CommandBuffer* const>  command_buffers; ///< Closed and recorded for this queue type.
        Span<const SubmitPoint>     wait_points;     ///< Finish these before starting.
        Span<const SwapchainHandle> swapchains;      ///< Acquired swapchains that this work renders to.
    };

    /**
     * @brief The GPU. Owns all resources, command buffers and frames.
     *
     * Creation returns InvalidArgument for a malformed descriptor, OutOfMemory beyond the budget, OutOfCapacity beyond
     * the fixed limits and Unsupported for a format or feature the GPU lacks. Destruction invalidates the handle at
     * once and releases the memory when the GPU has finished the current frame. Stale handles are fatal in every build.
     *
     * @par Device loss
     * The operation that notices a loss returns DeviceLost, as do all later creations, submissions and presentations.
     * Nothing recovers. Outstanding notifications complete with DeviceLost, waits end and points count as complete.
     *
     * @par Thread safety
     * Create, destroy and query from any thread. Submit and present from one thread at a time. Operations marked with
     * "main thread" belong to the thread that initialized the device.
     */
    class Device {
    public:
        Device()          = default;
        virtual ~Device() = default;

        Device(const Device&)            = delete;
        Device& operator=(const Device&) = delete;

        [[nodiscard]] virtual const DeviceCaps& get_caps() const noexcept = 0;

        /** @brief Whether textures of the format can have all given usages. */
        [[nodiscard]] virtual bool supports_format(Format format, Flags<TextureUsage> usage) const noexcept = 0;

        /** @brief Stays true after the first detected loss. */
        [[nodiscard]] virtual bool is_lost() const noexcept = 0;

        /** @brief Current memory use, for example for streaming decisions. */
        [[nodiscard]] virtual MemoryStats get_memory_stats() const noexcept = 0;

        /** @brief Statistics of the last completed frame. Zero without WG_ENABLE_STATS. Any thread. */
        [[nodiscard]] virtual DeviceStats get_stats() const noexcept = 0;

        /**
         * @brief GPU times of the last completed frame in the order of their start. Valid until the next begin_frame.
         * Empty in Shipping and without support for timestamps.
         */
        [[nodiscard]] virtual Span<const RegionTime> get_region_times() const noexcept = 0;

        [[nodiscard]] virtual Result<BufferHandle> create_buffer(const BufferDesc& desc) noexcept         = 0;
        [[nodiscard]] virtual Result<TextureHandle> create_texture(const TextureDesc& desc) noexcept      = 0;
        [[nodiscard]] virtual Result<TextureViewHandle> create_view(const TextureViewDesc& desc) noexcept = 0;
        [[nodiscard]] virtual Result<SamplerHandle> create_sampler(const SamplerDesc& desc) noexcept      = 0;
        [[nodiscard]] virtual Result<ShaderHandle> create_shader(const ShaderDesc& desc) noexcept         = 0;

        /** @brief Compile driver code, which can take many milliseconds. Never call it during a frame's work. */
        [[nodiscard]] virtual Result<GraphicsPipelineHandle>
        create_pipeline(const GraphicsPipelineDesc& desc) noexcept = 0;
        [[nodiscard]] virtual Result<ComputePipelineHandle>
        create_pipeline(const ComputePipelineDesc& desc) noexcept = 0;

        virtual void destroy(BufferHandle buffer) noexcept             = 0;
        virtual void destroy(TextureHandle texture) noexcept           = 0; ///< Also destroys all of its views.
        virtual void destroy(TextureViewHandle view) noexcept          = 0; ///< Never pass a default view.
        virtual void destroy(SamplerHandle sampler) noexcept           = 0;
        virtual void destroy(ShaderHandle shader) noexcept             = 0;
        virtual void destroy(GraphicsPipelineHandle pipeline) noexcept = 0;
        virtual void destroy(ComputePipelineHandle pipeline) noexcept  = 0;

        /** @brief Properties of a texture, including swapchain images, without its name. */
        [[nodiscard]] virtual TextureDesc get_desc(TextureHandle texture) const noexcept = 0;

        /** @brief View of the whole texture, created with it. */
        [[nodiscard]] virtual TextureViewHandle get_default_view(TextureHandle texture) const noexcept = 0;

        /** @brief Constant position in the matching bindless table. Textures need the Sampled usage. */
        [[nodiscard]] virtual TextureIndex get_shader_index(TextureViewHandle view) const noexcept = 0;
        [[nodiscard]] virtual SamplerIndex get_shader_index(SamplerHandle sampler) const noexcept  = 0;

        [[nodiscard]] TextureIndex get_shader_index(TextureHandle texture) const noexcept {
            return get_shader_index(get_default_view(texture));
        }

        /** @brief Persistently mapped contents of an Upload or Readback buffer, empty for GpuOnly. */
        [[nodiscard]] virtual Span<byte> get_mapped_data(BufferHandle buffer) const noexcept = 0;

        /** @brief Copy the driver's pipeline cache and return its size. An empty buffer only queries the size. */
        [[nodiscard]] virtual Result<usize> read_pipeline_cache(Span<byte> buffer) noexcept = 0;

        /**
         * @brief Wait for the oldest frame, recycle its memory and publish finished notifications.
         * Main thread. The frame begins even if the device is lost, so that running code can finish it.
         */
        virtual Status begin_frame() noexcept = 0;

        /** @brief Main thread. All command buffers of the frame must be submitted or discarded. */
        virtual void end_frame() noexcept = 0;

        /**
         * @brief Wait for all submitted work, release destroyed resources and publish every notification.
         * Main thread, outside a frame. Call it before draining a completion queue during shutdown.
         */
        virtual Status wait_idle() noexcept = 0;

        /**
         * @brief Return OutOfCapacity if the frame has no space left. The default alignment allows binding.
         * Any thread, during a frame.
         */
        [[nodiscard]] virtual Result<FrameData>
        allocate_frame_data(u64 size, u64 alignment = BUFFER_BINDING_ALIGNMENT) noexcept = 0;

        /**
         * @brief Start recording for the current frame. Exceeding DeviceDesc::max_command_buffers is fatal.
         * Any thread, but only one at a time per recording slot. The slot is usually the worker index.
         */
        [[nodiscard]] virtual CommandBuffer& acquire_command_buffer(QueueType queue, u32 recording_slot) noexcept = 0;

        /** @brief Drop a closed command buffer instead of submitting it. */
        virtual void discard(CommandBuffer& command_buffer) noexcept = 0;

        [[nodiscard]] virtual Result<SubmitPoint> submit(const SubmitDesc& desc) noexcept = 0;

        /** @brief Check without blocking. Any thread. */
        [[nodiscard]] virtual bool is_complete(SubmitPoint point) const noexcept = 0;

        /**
         * @brief Publish one completion when the GPU has reached the point. Any thread.
         * Return OutOfCapacity without effect if the queue or the device has no space.
         */
        virtual Status notify(SubmitPoint point, CompletionQueue& queue, u64 user_data) noexcept = 0;

        /** @brief Main thread. Requires DeviceDesc::needs_presentation. */
        [[nodiscard]] virtual Result<SwapchainHandle> create_swapchain(const SwapchainDesc& desc) noexcept = 0;

        /** @brief Main thread, outside a frame. Waits until the GPU no longer uses the images. */
        virtual void destroy(SwapchainHandle swapchain) noexcept = 0;

        /** @brief Main thread, without an acquired image. Invalidates the image handles. The size is in pixels. */
        virtual Status resize(SwapchainHandle swapchain, u32 width, u32 height) noexcept = 0;

        [[nodiscard]] virtual SwapchainInfo get_swapchain_info(SwapchainHandle swapchain) const noexcept = 0;

        /** @brief Main thread, once per frame. Render to and present every image that is not outdated. */
        [[nodiscard]] virtual Result<SwapchainImage> acquire(SwapchainHandle swapchain) noexcept = 0;

        /** @brief Show the acquired images after the last submission that renders to them. */
        virtual Status present(Span<const SwapchainHandle> swapchains) noexcept = 0;
    };

} // namespace wmoge::rhi
