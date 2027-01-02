// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "thread_internal.hpp"

#include <wmoge/core/fixed_string.hpp>

#include <pthread.h>
#include <pthread/qos.h>
#include <sched.h>

namespace wmoge::platform {

    u64 get_current_thread_id() noexcept {
        __uint64_t id = 0;
        pthread_threadid_np(nullptr, &id);
        return id;
    }

    namespace native {

        void set_current_thread_name(StringView name) noexcept {
            const FixedString<Thread::MAX_NAME_SIZE> native_name{name};
            pthread_setname_np(native_name.c_str());
        }

        bool set_current_thread_priority(ThreadPriority priority) noexcept {
            switch (priority) {
                case ThreadPriority::Low:
                    return pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0) == 0;
                case ThreadPriority::Normal:
                    return true;
                case ThreadPriority::High:
                    return pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0;
                case ThreadPriority::Realtime: {
                    sched_param parameters{};
                    parameters.sched_priority = sched_get_priority_max(SCHED_RR);
                    return pthread_setschedparam(pthread_self(), SCHED_RR, &parameters) == 0;
                }
            }

            return false;
        }

    } // namespace native

} // namespace wmoge::platform
