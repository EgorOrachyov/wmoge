// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/completion_queue.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::rhi {

    class CommandBuffer;

    enum class QueueType : u8 {
        Graphics,
        Compute,  ///< Runs on Graphics if the GPU has no such queue.
        Transfer, ///< Runs on Graphics if the GPU has no such queue. Copies and barriers only.
        Count,
    };

    /** @brief Position on the timeline of one queue. The default point is always complete. */
    struct SubmitPoint {
        QueueType queue = QueueType::Graphics;
        u64       value = 0;

        constexpr bool operator==(const SubmitPoint&) const noexcept = default;
    };

    /** @brief Outcome of GPU work requested through Device::notify or Uploader::submit. */
    struct Completion {
        Status      status; ///< DeviceLost if the work may not have finished.
        u64         user_data = 0;
        SubmitPoint point;
    };

    using CompletionQueue     = wmoge::CompletionQueue<Completion>;
    using CompletionQueueDesc = wmoge::CompletionQueueDesc<Completion>;

} // namespace wmoge::rhi
