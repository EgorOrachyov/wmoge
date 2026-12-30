// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/resource_pool.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/stats.hpp>
#include <wmoge/rhi/uploader.hpp>

#include <array>
#include <mutex>

namespace wmoge::rhi::detail {

    /** @brief Staging memory and the uploads that pass through it. */
    class UploadQueue {
    public:
        UploadQueue(Device& device, SystemAllocator& allocator) noexcept
            : m_device(device),
              m_allocator(allocator),
              m_ranges(allocator),
              m_queued(allocator),
              m_recording(allocator),
              m_running(allocator) {}
        ~UploadQueue();

        UploadQueue(const UploadQueue&)            = delete;
        UploadQueue& operator=(const UploadQueue&) = delete;

        Status initialize(const UploaderDesc& desc) noexcept;

        Result<StagingBlock> reserve(u64 size) noexcept;
        Status submit(const BufferUploadDesc& desc) noexcept;
        Status submit(const TextureUploadDesc& desc) noexcept;
        void cancel(StagingHandle block) noexcept;

        Status flush(u32 recording_slot) noexcept;
        void publish(CommandBuffer& command_buffer) noexcept;

        /** @brief Complete all uploads of one queue, or of every queue for null. */
        void cancel_all(const CompletionQueue* queue) noexcept;

        [[nodiscard]] UploaderStats get_stats() const noexcept;

    private:
        struct Block {
            u64  offset       = 0;
            u64  size         = 0;
            bool is_submitted = false;
        };

        struct Range {
            u64 offset = 0;
            u64 size   = 0;
        };

        struct Upload {
            StagingHandle        block;
            u64                  staging_offset = 0;
            BufferHandle         buffer;
            BufferRange          buffer_range;
            TextureHandle        texture;
            u32                  region_count = 0;
            Flags<ResourceState> final_state;
            Flags<ShaderStage>   final_stages;
            CompletionQueue*     queue     = nullptr;
            u64                  user_data = 0;
            SubmitPoint          point;

            std::array<TextureUploadRegion, TextureUploadDesc::MAX_REGIONS> regions{};
        };

        Status enqueue(Upload& upload, u64 used_size) noexcept;
        void release(StagingHandle block) noexcept;
        void count_uploaded() noexcept;
        void report_stats() const noexcept;
        void complete_recording(Status status) noexcept;
        void record(CommandBuffer& command_buffer) noexcept;
        void record_copy(CommandBuffer& command_buffer, const Upload& upload) const noexcept;

        /** @brief Move the uploads of one queue, or of every queue for null, to the recording list. */
        void take(Array<Upload>& uploads, const CompletionQueue* queue) noexcept;

    private:
        Device&          m_device;
        SystemAllocator& m_allocator;
        BufferHandle     m_staging;
        Span<byte>       m_data;
        u32              m_max_uploads = 0;

        mutable std::mutex                    m_mutex; ///< Protects the blocks, ranges, queued uploads and statistics.
        backend::ResourcePool<Block, Staging> m_blocks;
        Array<Range>                          m_ranges; ///< Reserved memory ordered by offset.
        Array<Upload>                         m_queued;
#if WG_ENABLE_STATS
        UploaderStats m_stats; ///< The block count comes from the pool.
#endif

        Array<Upload> m_recording; ///< Used by the calling operation, which never overlaps with others.
        Array<Upload> m_running;   ///< Submitted and not yet published.
    };

} // namespace wmoge::rhi::detail
