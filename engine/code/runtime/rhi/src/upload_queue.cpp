// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "upload_queue_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/rhi/validation.hpp>

#include <algorithm>

namespace wmoge::rhi::detail {

    namespace {

        /** @brief Suits the copy alignment of current GPUs. */
        constexpr u64 STAGING_ALIGNMENT = 256;

        constexpr u64 REGION_ALIGNMENT = 16;

        /** @brief Collects barriers, so that the backend receives few large batches. */
        class BarrierBatch {
        public:
            explicit BarrierBatch(CommandBuffer& command_buffer) noexcept
                : m_command_buffer(command_buffer) {}
            ~BarrierBatch() { flush(); }

            BarrierBatch(const BarrierBatch&)            = delete;
            BarrierBatch& operator=(const BarrierBatch&) = delete;

            void add(const Barrier& barrier) noexcept {
                if (m_barriers.full()) {
                    flush();
                }

                m_barriers.push_back(barrier);
            }

            void flush() noexcept {
                if (!m_barriers.empty()) {
                    m_command_buffer.barrier(m_barriers.as_span());
                    m_barriers.clear();
                }
            }

        private:
            CommandBuffer&          m_command_buffer;
            FixedArray<Barrier, 32> m_barriers;
        };

        /** @brief Add one barrier for a buffer, or one per region of a texture. */
        template<typename Upload>
        void add_barriers(BarrierBatch& batch, const Upload& upload, Barrier barrier) noexcept {
            if (upload.buffer) {
                barrier.buffer       = upload.buffer;
                barrier.buffer_range = upload.buffer_range;
                batch.add(barrier);
                return;
            }

            barrier.texture = upload.texture;
            for (u32 i = 0; i < upload.region_count; ++i) {
                const TextureUploadRegion& region = upload.regions[i];
                barrier.texture_range             = {region.mip, 1, region.base_layer, region.layer_count};
                batch.add(barrier);
            }
        }

        /** @brief Hand the destination over from the transfer to the graphics queue. */
        template<typename Upload>
        [[nodiscard]] Barrier make_final_barrier(const Upload& upload) noexcept {
            return {
                .before            = ResourceState::CopyDestination,
                .after             = upload.final_state,
                .after_stages      = upload.final_stages,
                .source_queue      = QueueType::Transfer,
                .destination_queue = QueueType::Graphics,
            };
        }

    } // namespace

    UploadQueue::~UploadQueue() {
        cancel_all(nullptr);
        if (m_blocks.is_initialized() && !m_blocks->empty()) {
            WG_LOG_WARNING(LOG_RHI, "{} staging blocks were neither submitted nor cancelled", m_blocks->size());
        }

        if (m_staging) {
            m_device.destroy(m_staging);
        }
    }

    Status UploadQueue::initialize(const UploaderDesc& desc) noexcept {
        if (desc.staging_size < STAGING_ALIGNMENT || desc.max_uploads == 0) {
            return StatusCode::InvalidArgument;
        }

        const AllocationMeta meta = WG_ALLOC_META("rhi uploads");
        WG_TRY(m_blocks.initialize(m_allocator, desc.max_uploads, meta));
        WG_TRY(m_ranges.try_reserve(desc.max_uploads, meta));
        WG_TRY(m_queued.try_reserve(desc.max_uploads, meta));
        WG_TRY(m_recording.try_reserve(desc.max_uploads, meta));
        WG_TRY(m_running.try_reserve(desc.max_uploads, meta));

        const Result<BufferHandle> staging = m_device.create_buffer({
            .name   = "staging",
            .size   = desc.staging_size,
            .usage  = BufferUsage::CopySource,
            .memory = MemoryKind::Upload,
        });
        WG_TRY(staging.status());
        m_staging = staging.value();
        m_data    = m_device.get_mapped_data(m_staging);
        return StatusCode::Ok;
    }

    Result<StagingBlock> UploadQueue::reserve(u64 size) noexcept {
        if (size == 0) {
            return StatusCode::InvalidArgument;
        }

        if (size > m_data.size()) {
            return StatusCode::OutOfCapacity;
        }

        const u64             reserved = (size + STAGING_ALIGNMENT - 1) & ~(STAGING_ALIGNMENT - 1);
        const std::lock_guard lock(m_mutex);
        if (!m_blocks.has_space()) {
            return StatusCode::OutOfCapacity;
        }

        u64   offset   = 0;
        usize position = 0;
        for (; position < m_ranges.size() && m_ranges[position].offset - offset < reserved; ++position) {
            offset = m_ranges[position].offset + m_ranges[position].size;
        }

        // The last block may end inside the alignment padding.
        if (offset >= m_data.size() || size > m_data.size() - offset) {
            return StatusCode::OutOfCapacity;
        }

#if WG_ENABLE_STATS
        m_stats.staging_used += reserved;
#endif
        m_ranges.push_back({.offset = offset, .size = reserved});
        std::rotate(m_ranges.begin() + static_cast<isize>(position), m_ranges.end() - 1, m_ranges.end());
        return StagingBlock{
            .handle = m_blocks->emplace(Block{.offset = offset, .size = size}),
            .data   = m_data.subspan(static_cast<usize>(offset), static_cast<usize>(size)),
        };
    }

    Status UploadQueue::submit(const BufferUploadDesc& desc) noexcept {
        if (!desc.destination || desc.size == 0) {
            return StatusCode::InvalidArgument;
        }

        Upload upload{
            .block        = desc.block,
            .buffer       = desc.destination,
            .buffer_range = {.offset = desc.destination_offset, .size = desc.size},
            .final_state  = desc.final_state,
            .final_stages = desc.final_stages,
            .queue        = desc.queue,
            .user_data    = desc.user_data,
        };
        return enqueue(upload, desc.size);
    }

    Status UploadQueue::submit(const TextureUploadDesc& desc) noexcept {
        if (!desc.destination || desc.regions.empty() || desc.regions.size() > TextureUploadDesc::MAX_REGIONS) {
            return StatusCode::InvalidArgument;
        }

        Upload upload{
            .block        = desc.block,
            .texture      = desc.destination,
            .region_count = static_cast<u32>(desc.regions.size()),
            .final_state  = desc.final_state,
            .final_stages = desc.final_stages,
            .queue        = desc.queue,
            .user_data    = desc.user_data,
        };
        u64 used_size = 0;
        for (const TextureUploadRegion& region : desc.regions) {
            if (region.offset % REGION_ALIGNMENT != 0 || region.layer_count == 0
                || region.layer_count == ALL_REMAINING) {
                return StatusCode::InvalidArgument;
            }

            used_size = std::max(used_size, region.offset + 1);
        }

        std::ranges::copy(desc.regions, upload.regions.begin());
        return enqueue(upload, used_size);
    }

    void UploadQueue::cancel(StagingHandle block) noexcept {
        const std::lock_guard lock(m_mutex);
        WG_VERIFY(!m_blocks->get(block).is_submitted, "The block was already submitted");
        release(block);
    }

    Status UploadQueue::flush(u32 recording_slot) noexcept {
        WG_PROFILE_SCOPE("flush uploads");
        take(m_queued, nullptr);
        if (m_recording.empty()) {
            report_stats();
            return StatusCode::Ok;
        }

        CommandBuffer& command_buffer = m_device.acquire_command_buffer(QueueType::Transfer, recording_slot);
        record(command_buffer);
        command_buffer.close();

        CommandBuffer* const      command_buffers[] = {&command_buffer};
        const Result<SubmitPoint> point =
            m_device.submit({.queue = QueueType::Transfer, .command_buffers = command_buffers});
        if (!point) {
            complete_recording(point.status());
            return point.status();
        }

        count_uploaded();
        report_stats();
        for (Upload& upload : m_recording) {
            upload.point = point.value();
            m_running.push_back(upload);
        }

        m_recording.clear();
        return StatusCode::Ok;
    }

    void UploadQueue::publish(CommandBuffer& command_buffer) noexcept {
        WG_PROFILE_SCOPE("publish uploads");
        WG_ASSERT(command_buffer.get_queue() == QueueType::Graphics, "Publish on the graphics queue");
        usize kept = 0;
        for (const Upload& upload : m_running) {
            if (m_device.is_complete(upload.point)) {
                m_recording.push_back(upload);
            } else {
                m_running[kept++] = upload;
            }
        }

        m_running.resize(kept);
        {
            BarrierBatch batch(command_buffer);
            for (const Upload& upload : m_recording) {
                add_barriers(batch, upload, make_final_barrier(upload));
            }
        }

        complete_recording(m_device.is_lost() ? StatusCode::DeviceLost : StatusCode::Ok);
    }

    void UploadQueue::cancel_all(const CompletionQueue* queue) noexcept {
        const bool is_running =
            std::ranges::any_of(m_running, [&](const Upload& upload) { return !queue || upload.queue == queue; });
        if (is_running) {
            static_cast<void>(m_device.wait_idle());
        }

        take(m_queued, queue);
        take(m_running, queue);
        complete_recording(m_device.is_lost() ? StatusCode::DeviceLost : StatusCode::Cancelled);
    }

    UploaderStats UploadQueue::get_stats() const noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        UploaderStats         stats = m_stats;
        stats.block_count           = static_cast<u32>(m_blocks->size());
        return stats;
#else
        return {};
#endif
    }

    Status UploadQueue::enqueue(Upload& upload, u64 used_size) noexcept {
        Barrier barrier = make_final_barrier(upload);
        barrier.buffer  = upload.buffer;
        barrier.texture = upload.texture;
        WG_TRY(validate(barrier));
        if (!upload.queue) {
            return StatusCode::InvalidArgument;
        }

        const std::lock_guard lock(m_mutex);
        Block&                block = m_blocks->get(upload.block);
        WG_VERIFY(!block.is_submitted, "The block was already submitted");
        if (used_size > block.size) {
            return StatusCode::InvalidArgument;
        }

        if (!upload.queue->try_reserve()) {
            return StatusCode::OutOfCapacity;
        }

        block.is_submitted    = true;
        upload.staging_offset = block.offset;
        m_queued.push_back(upload);
        return StatusCode::Ok;
    }

    void UploadQueue::release(StagingHandle block) noexcept {
        const u64  offset = m_blocks->get(block).offset;
        const auto range  = std::ranges::lower_bound(m_ranges, offset, {}, &Range::offset);
#if WG_ENABLE_STATS
        m_stats.staging_used -= range->size;
#endif
        m_ranges.remove_at(static_cast<usize>(range - m_ranges.begin()));
        m_blocks->destroy(block);
    }

    void UploadQueue::count_uploaded() noexcept {
#if WG_ENABLE_STATS
        const std::lock_guard lock(m_mutex);
        for (const Upload& upload : m_recording) {
            m_stats.uploaded_bytes += m_blocks->get(upload.block).size;
        }
#endif
    }

    void UploadQueue::report_stats() const noexcept {
#if WG_ENABLE_PROFILING && WG_ENABLE_STATS
        const UploaderStats stats = get_stats();
        WG_PROFILE_VALUE("rhi staging used", stats.staging_used);
        WG_PROFILE_VALUE("rhi staging blocks", stats.block_count);
        WG_PROFILE_VALUE("rhi uploaded bytes", stats.uploaded_bytes);
#endif
    }

    void UploadQueue::complete_recording(Status status) noexcept {
        {
            const std::lock_guard lock(m_mutex);
            for (const Upload& upload : m_recording) {
                release(upload.block);
            }
        }

        for (const Upload& upload : m_recording) {
            upload.queue->publish({.status = status, .user_data = upload.user_data, .point = upload.point});
        }

        m_recording.clear();
    }

    void UploadQueue::record(CommandBuffer& command_buffer) noexcept {
        BarrierBatch batch(command_buffer);
        for (const Upload& upload : m_recording) {
            add_barriers(
                batch,
                upload,
                {
                    .before            = ResourceState::Undefined,
                    .after             = ResourceState::CopyDestination,
                    .source_queue      = QueueType::Transfer,
                    .destination_queue = QueueType::Transfer,
                }
            );
        }

        batch.flush();
        for (const Upload& upload : m_recording) {
            record_copy(command_buffer, upload);
        }

        for (const Upload& upload : m_recording) {
            add_barriers(batch, upload, make_final_barrier(upload));
        }
    }

    void UploadQueue::record_copy(CommandBuffer& command_buffer, const Upload& upload) const noexcept {
        if (upload.buffer) {
            command_buffer.copy_buffer({
                .source             = m_staging,
                .source_offset      = upload.staging_offset,
                .destination        = upload.buffer,
                .destination_offset = upload.buffer_range.offset,
                .size               = upload.buffer_range.size,
            });
            return;
        }

        for (u32 i = 0; i < upload.region_count; ++i) {
            const TextureUploadRegion& region = upload.regions[i];
            command_buffer.copy_buffer_to_texture({
                .buffer        = m_staging,
                .buffer_offset = upload.staging_offset + region.offset,
                .region        = {
                    .texture     = upload.texture,
                    .mip         = region.mip,
                    .base_layer  = region.base_layer,
                    .layer_count = region.layer_count,
                },
            });
        }
    }

    void UploadQueue::take(Array<Upload>& uploads, const CompletionQueue* queue) noexcept {
        const std::lock_guard lock(m_mutex);
        usize                 kept = 0;
        for (const Upload& upload : uploads) {
            if (!queue || upload.queue == queue) {
                m_recording.push_back(upload);
            } else {
                uploads[kept++] = upload;
            }
        }

        uploads.resize(kept);
    }

} // namespace wmoge::rhi::detail
