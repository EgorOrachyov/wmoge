// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/job_registry.hpp>

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>

namespace wmoge::jobs {

    Status JobRegistry::initialize(const JobRegistryDesc& desc) noexcept {
        WG_VERIFY(m_jobs.capacity() == 0, "The job registry is already initialized");
        WG_TRY(m_jobs.try_reserve(desc.max_jobs, WG_ALLOC_META("job registry")));
        return m_accesses.try_reserve(desc.max_accesses, WG_ALLOC_META("job registry accesses"));
    }

    Status JobRegistry::add_single(StringId name, JobFunction function, const JobDesc& desc) noexcept {
        const detail::JobBehavior behavior{
            .id         = name,
            .type       = JobType::Single,
            .priority   = desc.priority,
            .should_run = desc.should_run,
            .function   = function,
            .data       = desc.data,
        };
        return add_job(behavior, function != nullptr, desc.reads, desc.writes);
    }

    Status JobRegistry::add_main_thread(StringId name, JobFunction function, const JobDesc& desc) noexcept {
        const detail::JobBehavior behavior{
            .id         = name,
            .type       = JobType::MainThread,
            .priority   = desc.priority,
            .should_run = desc.should_run,
            .function   = function,
            .data       = desc.data,
        };
        return add_job(behavior, function != nullptr, desc.reads, desc.writes);
    }

    Status JobRegistry::add_parallel(StringId name, JobFunction function, const ParallelJobDesc& desc) noexcept {
        const detail::JobBehavior behavior{
            .id         = name,
            .type       = JobType::Parallel,
            .priority   = desc.priority,
            .grain      = desc.grain,
            .should_run = desc.should_run,
            .function   = function,
            .count      = desc.count,
            .data       = desc.data,
        };
        return add_job(behavior, function != nullptr && desc.count != nullptr, desc.reads, desc.writes);
    }

    Status JobRegistry::add_subgraph(StringId name, SubgraphFunction function, const JobDesc& desc) noexcept {
        const detail::JobBehavior behavior{
            .id         = name,
            .type       = JobType::Subgraph,
            .priority   = desc.priority,
            .should_run = desc.should_run,
            .subgraph   = function,
            .data       = desc.data,
        };
        return add_job(behavior, function != nullptr, desc.reads, desc.writes);
    }

    Status JobRegistry::add_external(StringId name, ExternalFunction function, const JobDesc& desc) noexcept {
        const detail::JobBehavior behavior{
            .id         = name,
            .type       = JobType::External,
            .priority   = desc.priority,
            .should_run = desc.should_run,
            .external   = function,
            .data       = desc.data,
        };
        return add_job(behavior, function != nullptr, desc.reads, desc.writes);
    }

    Status JobRegistry::add_job(
        const detail::JobBehavior&      behavior,
        bool                            has_function,
        std::initializer_list<StringId> reads,
        std::initializer_list<StringId> writes
    ) noexcept {
        if (m_is_frozen) {
            WG_LOG_ERROR(LOG_JOBS, "Job {} was registered after the first graph was compiled", behavior.id);
            return StatusCode::InvalidArgument;
        }

        if (behavior.id.is_null() || !has_function || behavior.grain == 0 || behavior.priority > Priority::Low) {
            WG_LOG_ERROR(LOG_JOBS, "Job {} needs a name, its functions, a grain and a valid priority", behavior.id);
            return StatusCode::InvalidArgument;
        }

        if (find(behavior.id)) {
            WG_LOG_ERROR(LOG_JOBS, "Job {} is registered twice", behavior.id);
            return StatusCode::InvalidArgument;
        }

        if (m_jobs.full() || reads.size() + writes.size() > m_accesses.capacity() - m_accesses.size()) {
            return StatusCode::OutOfCapacity;
        }

        m_jobs.push_back({
            .behavior     = behavior,
            .first_access = static_cast<u32>(m_accesses.size()),
            .read_count   = static_cast<u32>(reads.size()),
            .write_count  = static_cast<u32>(writes.size()),
        });
        m_accesses.append({reads.begin(), reads.size()});
        m_accesses.append({writes.begin(), writes.size()});
        return StatusCode::Ok;
    }

    const detail::JobRecord* JobRegistry::find(StringId name) const noexcept {
        for (const detail::JobRecord& job : m_jobs) {
            if (job.behavior.id == name) {
                return &job;
            }
        }

        return nullptr;
    }

} // namespace wmoge::jobs
