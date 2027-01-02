// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/completion_queue.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/jobs/job_context.hpp>
#include <wmoge/jobs/priority.hpp>

namespace wmoge::jobs {

    struct Task;
    using TaskHandle = Handle<Task>;

    /** @brief The single result of an accepted task. */
    struct Completion {
        TaskHandle task;          ///< Already stale. Identifies the submission.
        Status     status;        ///< First reported failure, Cancelled or Ok.
        u64        user_data = 0; ///< Copied from the descriptor.
    };

    using CompletionQueue     = wmoge::CompletionQueue<Completion>;
    using CompletionQueueDesc = wmoge::CompletionQueueDesc<Completion>;

    /** @brief Independent background work. Keep the data valid until its completion is polled. */
    struct TaskDesc {
        JobFunction      function  = nullptr;
        void*            data      = nullptr;
        u32              count     = 0; ///< Items split into chunks. Leave at zero together with the grain to run once.
        u32              grain     = 0; ///< Items per chunk. With a grain and no items, the task completes at once.
        Priority         priority  = Priority::Normal;
        CompletionQueue* queue     = nullptr; ///< Required. Receives the completion.
        u64              user_data = 0;
    };

} // namespace wmoge::jobs
