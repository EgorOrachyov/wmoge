// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/async_io.hpp>

#include "io_scheduler_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <memory>

namespace wmoge::io {

    Status AsyncIo::initialize(const AsyncIoDesc& desc) noexcept {
        WG_VERIFY(!m_scheduler, "Asynchronous IO is already initialized");
        WG_VERIFY(m_file_system.m_table != nullptr, "Initialize the file system first");
        void* const storage = m_allocator.try_allocate(
            sizeof(detail::IoScheduler),
            alignof(detail::IoScheduler),
            WG_ALLOC_META("io scheduler")
        );
        if (!storage) {
            return StatusCode::OutOfMemory;
        }

        m_scheduler =
            std::construct_at(static_cast<detail::IoScheduler*>(storage), *m_file_system.m_table, m_allocator);
        const Status status = m_scheduler->initialize(desc);
        if (!status) {
            shutdown();
        }

        return status;
    }

    void AsyncIo::shutdown() noexcept {
        if (m_scheduler) {
            std::destroy_at(m_scheduler);
            m_allocator.deallocate(m_scheduler);
            m_scheduler = nullptr;
        }
    }

    Status AsyncIo::submit(const ReadDesc& request, IoRequestHandle* out_handle) noexcept {
        return submit(Span<const ReadDesc>(&request, 1), Span<IoRequestHandle>(out_handle, out_handle ? 1 : 0));
    }

    Status AsyncIo::submit(const OpenDesc& request, IoRequestHandle* out_handle) noexcept {
        return submit(Span<const OpenDesc>(&request, 1), Span<IoRequestHandle>(out_handle, out_handle ? 1 : 0));
    }

    Status AsyncIo::submit(const WriteFileDesc& request, IoRequestHandle* out_handle) noexcept {
        return submit(Span<const WriteFileDesc>(&request, 1), Span<IoRequestHandle>(out_handle, out_handle ? 1 : 0));
    }

    Status AsyncIo::submit(Span<const ReadDesc> requests, Span<IoRequestHandle> out_handles) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->submit(requests, out_handles);
    }

    Status AsyncIo::submit(Span<const OpenDesc> requests, Span<IoRequestHandle> out_handles) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->submit(requests, out_handles);
    }

    Status AsyncIo::submit(Span<const WriteFileDesc> requests, Span<IoRequestHandle> out_handles) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->submit(requests, out_handles);
    }

    void AsyncIo::cancel(IoRequestHandle request) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->cancel(request);
    }

    void AsyncIo::cancel_all(const CompletionQueue& queue) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->cancel_all(&queue);
    }

    void AsyncIo::set_priority(IoRequestHandle request, Priority priority) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->set_priority(request, priority);
    }

    AsyncIoStats AsyncIo::get_stats() const noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->get_stats();
    }

    void AsyncIo::reset_stats() noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->reset_stats();
    }

} // namespace wmoge::io
