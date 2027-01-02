// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/completion_queue.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>

namespace wmoge::io {

    struct IoRequest;
    using IoRequestHandle = Handle<IoRequest>;

    /** @brief The single result of an accepted request. */
    struct Completion {
        IoRequestHandle request; ///< Already stale. Identifies the submission.
        Status          status;
        u64             byte_count = 0; ///< Bytes read or written, or the size of an opened file. Zero on failure.
        u64             user_data  = 0; ///< Copied from the descriptor.
        FileHandle      file;           ///< Opened file, owned by the consumer. Null for all other results.
    };

    using CompletionQueue     = wmoge::CompletionQueue<Completion>;
    using CompletionQueueDesc = wmoge::CompletionQueueDesc<Completion>;

    /** @brief Wait for all accepted requests of a queue, discard the results and close files opened by them. */
    WG_ENGINE_API void drain(CompletionQueue& queue, FileSystem& file_system) noexcept;

} // namespace wmoge::io
