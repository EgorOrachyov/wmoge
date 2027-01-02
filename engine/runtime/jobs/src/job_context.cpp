// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/jobs/job_context.hpp>

#include "scheduler_internal.hpp"

#include <wmoge/core/assert.hpp>

namespace wmoge::jobs {

    bool JobContext::is_cancelled() const noexcept {
        return m_work.task && m_work.task->is_cancelled.load();
    }

    void JobContext::fail(Status status) noexcept {
        WG_VERIFY(m_work.task != nullptr, "Only background tasks can report a failure");
        WG_VERIFY(status.is_error());
        StatusCode expected = StatusCode::Ok;
        // Keep the first failure.
        static_cast<void>(m_work.task->failure.compare_exchange_strong(expected, status.get_code()));
    }

} // namespace wmoge::jobs
