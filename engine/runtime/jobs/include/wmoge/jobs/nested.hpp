// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_context.hpp>

namespace wmoge::jobs {

    /**
     * @brief Jobs created from inside a job. Only adapters for third-party libraries may include this header.
     *
     * The job that creates the group owns it, waits for it and keeps it on its stack. Jobs in the group may add more
     * but never wait or create groups. Main-thread jobs cannot own a group, except in serial mode.
     */
    class NestedJobGroup {
    public:
        WG_ENGINE_API explicit NestedJobGroup(JobContext& owner) noexcept;

        /** @brief Destroying a group with unfinished jobs is fatal. */
        WG_ENGINE_API ~NestedJobGroup();

        NestedJobGroup(const NestedJobGroup&)            = delete;
        NestedJobGroup& operator=(const NestedJobGroup&) = delete;

        /** @brief Take storage for unfinished jobs from the owner's scratch. Return OutOfCapacity if it is exhausted. */
        WG_ENGINE_API Status initialize(u32 capacity) noexcept;

        /** @brief Add a ready job from the owner or a job of this group. Return OutOfCapacity when full. */
        WG_ENGINE_API Status add(JobFunction function, void* data) noexcept;

        /** @brief Help run the group and return once no job is waiting or running. Owner only. */
        WG_ENGINE_API void wait() noexcept;

    private:
        JobContext&          m_owner;
        detail::NestedState* m_state = nullptr;
    };

} // namespace wmoge::jobs
