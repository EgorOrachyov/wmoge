// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/job_system.hpp>

#include "scheduler_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <memory>

namespace wmoge::jobs {

    Status JobSystem::initialize(const JobSystemDesc& desc) noexcept {
        WG_VERIFY(!m_scheduler, "The job system is already initialized");
        void* const storage = m_allocator.try_allocate(
            sizeof(detail::Scheduler),
            alignof(detail::Scheduler),
            WG_ALLOC_META("job scheduler")
        );
        if (!storage) {
            return StatusCode::OutOfMemory;
        }

        m_scheduler         = std::construct_at(static_cast<detail::Scheduler*>(storage), m_allocator);
        const Status status = m_scheduler->initialize(desc);
        if (!status) {
            shutdown();
        }

        return status;
    }

    void JobSystem::shutdown() noexcept {
        if (m_scheduler) {
            // Active tasks may still submit through this object, so clear the pointer last.
            std::destroy_at(m_scheduler);
            m_allocator.deallocate(m_scheduler);
            m_scheduler = nullptr;
        }
    }

    void JobSystem::execute(JobGraphInstance& instance) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->execute(instance);
    }

    Status JobSystem::submit(const TaskDesc& task, TaskHandle* out_handle) noexcept {
        return submit(Span<const TaskDesc>(&task, 1), Span<TaskHandle>(out_handle, out_handle ? 1 : 0));
    }

    Status JobSystem::submit(Span<const TaskDesc> tasks, Span<TaskHandle> out_handles) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->submit(tasks, out_handles);
    }

    void JobSystem::cancel(TaskHandle task) noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->cancel(task);
    }

    u32 JobSystem::get_worker_slot_count() const noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->get_worker_slot_count();
    }

    JobSystemStats JobSystem::get_stats() const noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        return m_scheduler->get_stats();
    }

    void JobSystem::reset_stats() noexcept {
        WG_VERIFY(m_scheduler != nullptr);
        m_scheduler->reset_stats();
    }

} // namespace wmoge::jobs
