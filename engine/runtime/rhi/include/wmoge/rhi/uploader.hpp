// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/stats.hpp>
#include <wmoge/rhi/submission.hpp>

namespace wmoge::rhi {

    namespace detail {
        class UploadQueue;
    } // namespace detail

    struct Staging;
    using StagingHandle = Handle<Staging>;

    struct UploaderDesc {
        MemoryDomainId memory_domain = 0;                ///< Charged for the CPU bookkeeping.
        u64            staging_size  = 64 * 1024 * 1024; ///< Bytes shared by all reserved blocks.
        u32            max_uploads   = 1'024;            ///< Reserved blocks and submitted uploads.
    };

    /** @brief Exclusive piece of staging memory. */
    struct StagingBlock {
        StagingHandle handle;
        Span<byte>    data; ///< Mapped. Write in order and never read.
    };

    /** @brief Fill a range of a new buffer with the start of the block. */
    struct BufferUploadDesc {
        StagingHandle        block;
        BufferHandle         destination;
        u64                  destination_offset = 0;
        u64                  size               = 0; ///< Bytes to copy.
        Flags<ResourceState> final_state;            ///< State on the graphics queue.
        Flags<ShaderStage>   final_stages;           ///< Required for shader states.
        CompletionQueue*     queue     = nullptr;    ///< Required.
        u64                  user_data = 0;
    };

    /** @brief One whole mip of consecutive layers, tightly packed. */
    struct TextureUploadRegion {
        u64 offset      = 0; ///< Within the block. A multiple of 16.
        u32 mip         = 0;
        u32 base_layer  = 0;
        u32 layer_count = 1;
    };

    /** @brief Fill new mips of a color texture. Later uploads can add the other mips. */
    struct TextureUploadDesc {
        static constexpr usize MAX_REGIONS = 16;

        StagingHandle                   block;
        TextureHandle                   destination;
        Span<const TextureUploadRegion> regions;
        Flags<ResourceState>            final_state;         ///< State of the regions on the graphics queue.
        Flags<ShaderStage>              final_stages;        ///< Required for shader states.
        CompletionQueue*                queue     = nullptr; ///< Required.
        u64                             user_data = 0;
    };

    /**
     * @brief Fills new GpuOnly resources through the transfer queue without blocking.
     *
     * Reserve a block, write it, then submit or cancel it. Submission returns OutOfCapacity if the completion queue is
     * full and InvalidArgument for a malformed descriptor. The caller then still owns the block. Keep the destination
     * alive until the completion, whose status is DeviceLost or the submission failure if the copy did not run.
     *
     * @par Thread safety
     * Reserve, submit and cancel from any thread. Flush from the submitting thread. Do not run publish or cancel_all
     * together with flush.
     */
    class Uploader {
    public:
        explicit Uploader(Device& device, MemoryDomainId memory_domain = 0) noexcept
            : m_device(device),
              m_allocator(memory_domain) {}
        ~Uploader() { shutdown(); }

        Uploader(const Uploader&)            = delete;
        Uploader& operator=(const Uploader&) = delete;

        /** @brief Create the staging buffer. The memory domain is fixed by the constructor. */
        WG_ENGINE_API Status initialize(const UploaderDesc& desc) noexcept;

        /** @brief Main thread, outside a frame. Consumers call cancel_all and drain their queues first. */
        WG_ENGINE_API void shutdown() noexcept;

        /** @brief Return OutOfCapacity if staging is full. Retry later or split the data. */
        [[nodiscard]] WG_ENGINE_API Result<StagingBlock> reserve(u64 size) noexcept;

        WG_ENGINE_API Status submit(const BufferUploadDesc& desc) noexcept;
        WG_ENGINE_API Status submit(const TextureUploadDesc& desc) noexcept;

        /** @brief Return a block that was not submitted. */
        WG_ENGINE_API void cancel(StagingHandle block) noexcept;

        /** @brief Record all queued copies and submit them to the transfer queue. Once per frame. */
        WG_ENGINE_API Status flush(u32 recording_slot) noexcept;

        /**
         * @brief Hand finished resources over to the graphics queue and publish their completions.
         * Submit the graphics command buffer before any other that uses these resources.
         */
        WG_ENGINE_API void publish(CommandBuffer& command_buffer) noexcept;

        /**
         * @brief Complete all uploads that report to the queue with Cancelled, so that it can be drained.
         * Main thread, outside a frame. Waits for the GPU if copies are running. Destroy the destinations afterwards.
         */
        WG_ENGINE_API void cancel_all(const CompletionQueue& queue) noexcept;

        /** @brief Zero without WG_ENABLE_STATS. Any thread. */
        [[nodiscard]] WG_ENGINE_API UploaderStats get_stats() const noexcept;

    private:
        Device&              m_device;
        SystemAllocator      m_allocator;
        detail::UploadQueue* m_queue = nullptr;
    };

} // namespace wmoge::rhi
