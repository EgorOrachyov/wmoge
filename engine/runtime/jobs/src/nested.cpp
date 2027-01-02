// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/nested.hpp>

#include "scheduler_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/numeric.hpp>

#include <memory>

namespace wmoge::jobs {

    NestedJobGroup::NestedJobGroup(JobContext& owner) noexcept
        : m_owner(owner) {
        WG_VERIFY(!owner.m_nested, "Jobs in a nested group cannot create another group");
        WG_VERIFY(
            owner.m_worker.index != 0 || owner.m_worker.scheduler->is_serial(),
            "Main-thread jobs cannot own a nested group"
        );
    }

    NestedJobGroup::~NestedJobGroup() {
        if (m_state) {
            WG_VERIFY(m_owner.m_worker.group->is_nested_idle(*m_state), "Wait for the nested group");
            std::destroy_at(m_state);
        }
    }

    Status NestedJobGroup::initialize(u32 capacity) noexcept {
        WG_VERIFY(!m_state, "The nested group is already initialized");
        usize size = 0;
        if (capacity == 0) {
            return StatusCode::InvalidArgument;
        }

        if (!try_multiply(static_cast<usize>(capacity), sizeof(detail::NestedJob), size)) {
            return StatusCode::OutOfCapacity;
        }

        ScratchAllocator& scratch = m_owner.m_scratch;
        void* const       state   = scratch.try_allocate(sizeof(detail::NestedState), alignof(detail::NestedState));
        void* const       storage = state ? scratch.try_allocate(size, alignof(detail::NestedJob)) : nullptr;
        if (!storage) {
            return StatusCode::OutOfCapacity;
        }

        m_state = std::construct_at(static_cast<detail::NestedState*>(state), m_owner.m_work);
        m_state->work.reset(m_owner.m_work.level);
        auto* const jobs = wmoge::detail::start_storage<detail::NestedJob>(storage, size);
        for (u32 i = capacity; i > 0; --i) {
            m_state->first_free = std::construct_at(jobs + i - 1, m_state->first_free);
        }

        return StatusCode::Ok;
    }

    Status NestedJobGroup::add(JobFunction function, void* data) noexcept {
        WG_VERIFY(m_state != nullptr && function != nullptr);
        const JobContext* const context = detail::Scheduler::get_current_context();
        WG_VERIFY(
            context == &m_owner || (context && context->m_nested == m_state),
            "Only the owner and jobs of a nested group can add to it"
        );

        // In serial mode the owner runs everything, because no other thread may help.
        detail::Worker& worker    = m_owner.m_worker;
        const bool      is_shared = !worker.scheduler->is_serial();
        return worker.group->add_nested(*m_state, function, data, is_shared) ? StatusCode::Ok
                                                                             : StatusCode::OutOfCapacity;
    }

    void NestedJobGroup::wait() noexcept {
        WG_VERIFY(m_state != nullptr);
        WG_VERIFY(detail::Scheduler::get_current_context() == &m_owner, "Only the owner can wait for a nested group");
        detail::Worker& worker = m_owner.m_worker;
        detail::Claim   claim;
        while (worker.group->wait_for_nested(*m_state, claim)) {
            worker.scheduler->run_nested(worker, claim, true);
        }
    }

} // namespace wmoge::jobs
