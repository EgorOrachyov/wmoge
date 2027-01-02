// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "thread_internal.hpp"

#include <wmoge/core/fixed_string.hpp>
#include <wmoge/platform/unicode.hpp>

#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace wmoge::platform {

    u64 get_current_thread_id() noexcept {
        return static_cast<u64>(syscall(SYS_gettid));
    }

    namespace native {

        void set_current_thread_name(StringView name) noexcept {
            constexpr usize                    MAX_NATIVE_SIZE = 15;
            const FixedString<MAX_NATIVE_SIZE> native_name{truncate_utf8(name, MAX_NATIVE_SIZE)};
            pthread_setname_np(pthread_self(), native_name.c_str());
        }

        bool set_current_thread_priority(ThreadPriority priority) noexcept {
            constexpr int LOW_NICENESS  = 10;
            constexpr int HIGH_NICENESS = -10;

            // Linux applies niceness to single threads.
            const auto thread = static_cast<id_t>(get_current_thread_id());
            switch (priority) {
                case ThreadPriority::Low:
                    return setpriority(PRIO_PROCESS, thread, LOW_NICENESS) == 0;
                case ThreadPriority::Normal:
                    return true;
                case ThreadPriority::High:
                    return setpriority(PRIO_PROCESS, thread, HIGH_NICENESS) == 0;
                case ThreadPriority::Realtime: {
                    sched_param parameters{};
                    parameters.sched_priority = sched_get_priority_min(SCHED_RR);
                    return pthread_setschedparam(pthread_self(), SCHED_RR, &parameters) == 0;
                }
            }

            return false;
        }

    } // namespace native

} // namespace wmoge::platform
