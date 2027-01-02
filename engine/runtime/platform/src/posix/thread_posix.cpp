// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"
#include "posix/native_posix_internal.hpp"
#include "thread_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <bit>
#include <limits>

#include <limits.h>
#include <pthread.h>
#include <unistd.h>

namespace wmoge::platform::native {

    namespace {

        static_assert(sizeof(pthread_t) == sizeof(uptr));

        void* thread_main(void* thread) {
            alignas(16) byte fault_stack[FAULT_STACK_SIZE];
            use_fault_stack(fault_stack);
            ThreadRunner::run(*static_cast<const Thread*>(thread));
            use_fault_stack(nullptr);
            return nullptr;
        }

    } // namespace

    Status create_thread(usize stack_size, const Thread& thread, uptr& out_native) noexcept {
        const usize page_size = static_cast<usize>(sysconf(_SC_PAGESIZE));
        const usize minimum   = static_cast<usize>(PTHREAD_STACK_MIN);
        if (stack_size > static_cast<usize>((std::numeric_limits<isize>::max)()) - minimum - FAULT_STACK_SIZE) {
            return StatusCode::InvalidArgument;
        }

        stack_size = stack_size > minimum ? stack_size : minimum;
        stack_size = (stack_size + FAULT_STACK_SIZE + page_size - 1) / page_size * page_size;

        pthread_attr_t attributes;
        if (const int error = pthread_attr_init(&attributes); error != 0) {
            return fail_native("Thread creation", error);
        }

        pthread_t native{};
        int       error = pthread_attr_setstacksize(&attributes, stack_size);
        if (error == 0) {
            error = pthread_create(&native, &attributes, &thread_main, const_cast<Thread*>(&thread));
        }

        pthread_attr_destroy(&attributes);
        if (error != 0) {
            return fail_native("Thread creation", error);
        }

        out_native = std::bit_cast<uptr>(native);
        return StatusCode::Ok;
    }

    void join_thread(uptr native) noexcept {
        const auto thread = std::bit_cast<pthread_t>(native);
        WG_VERIFY(pthread_equal(thread, pthread_self()) == 0, "A thread cannot join itself");
        const int error = pthread_join(thread, nullptr);
        WG_VERIFY(error == 0);
    }

} // namespace wmoge::platform::native
