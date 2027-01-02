// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/thread.hpp>

namespace wmoge::platform {

    /** @brief Entry point shared by the native backends. */
    struct ThreadRunner {
        static void run(const Thread& thread) noexcept;
    };

    namespace native {

        /** @brief Create a thread that reserves stack for fault reports, then calls ThreadRunner::run. */
        Status create_thread(usize stack_size, const Thread& thread, uptr& out_native) noexcept;

        /** @brief Wait for the thread and release it. Fatal from the thread itself. */
        void join_thread(uptr native) noexcept;

        void set_current_thread_name(StringView name) noexcept;

        /** @brief Return false if the OS denies the priority. */
        bool set_current_thread_priority(ThreadPriority priority) noexcept;

    } // namespace native

} // namespace wmoge::platform
