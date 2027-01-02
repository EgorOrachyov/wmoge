// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/io/completion.hpp>

namespace wmoge::io {

    void drain(CompletionQueue& queue, FileSystem& file_system) noexcept {
        queue.drain([&](const Completion& completion) {
            if (completion.file) {
                file_system.close(completion.file);
            }
        });
    }

} // namespace wmoge::io
