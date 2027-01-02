// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/uploader.hpp>

#include "upload_queue_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <memory>

namespace wmoge::rhi {

    Status Uploader::initialize(const UploaderDesc& desc) noexcept {
        WG_VERIFY(!m_queue, "The uploader is already initialized");
        void* const storage = m_allocator.try_allocate(
            sizeof(detail::UploadQueue),
            alignof(detail::UploadQueue),
            WG_ALLOC_META("rhi upload queue")
        );
        if (!storage) {
            return StatusCode::OutOfMemory;
        }

        m_queue             = std::construct_at(static_cast<detail::UploadQueue*>(storage), m_device, m_allocator);
        const Status status = m_queue->initialize(desc);
        if (!status) {
            shutdown();
        }

        return status;
    }

    void Uploader::shutdown() noexcept {
        if (m_queue) {
            std::destroy_at(m_queue);
            m_allocator.deallocate(m_queue);
            m_queue = nullptr;
        }
    }

    Result<StagingBlock> Uploader::reserve(u64 size) noexcept {
        WG_VERIFY(m_queue != nullptr);
        return m_queue->reserve(size);
    }

    Status Uploader::submit(const BufferUploadDesc& desc) noexcept {
        WG_VERIFY(m_queue != nullptr);
        return m_queue->submit(desc);
    }

    Status Uploader::submit(const TextureUploadDesc& desc) noexcept {
        WG_VERIFY(m_queue != nullptr);
        return m_queue->submit(desc);
    }

    void Uploader::cancel(StagingHandle block) noexcept {
        WG_VERIFY(m_queue != nullptr);
        m_queue->cancel(block);
    }

    Status Uploader::flush(u32 recording_slot) noexcept {
        WG_VERIFY(m_queue != nullptr);
        return m_queue->flush(recording_slot);
    }

    void Uploader::publish(CommandBuffer& command_buffer) noexcept {
        WG_VERIFY(m_queue != nullptr);
        m_queue->publish(command_buffer);
    }

    void Uploader::cancel_all(const CompletionQueue& queue) noexcept {
        WG_VERIFY(m_queue != nullptr);
        m_queue->cancel_all(&queue);
    }

    UploaderStats Uploader::get_stats() const noexcept {
        WG_VERIFY(m_queue != nullptr);
        return m_queue->get_stats();
    }

} // namespace wmoge::rhi
