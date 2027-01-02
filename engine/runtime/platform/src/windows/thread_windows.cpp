// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"
#include "thread_internal.hpp"
#include "windows/native_windows_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <limits>

#include <process.h>

namespace wmoge::platform {

    u64 get_current_thread_id() noexcept {
        return GetCurrentThreadId();
    }

    namespace native {

        namespace {

            constexpr ULONG FAULT_STACK_SIZE = 32 * 1024;

            unsigned __stdcall thread_main(void* thread) {
                reserve_fault_stack();
                ThreadRunner::run(*static_cast<const Thread*>(thread));
                return 0;
            }

        } // namespace

        void reserve_fault_stack() noexcept {
            ULONG size = FAULT_STACK_SIZE;
            SetThreadStackGuarantee(&size);
        }

        Status create_thread(usize stack_size, const Thread& thread, uptr& out_native) noexcept {
            if (stack_size > (std::numeric_limits<unsigned>::max)() - FAULT_STACK_SIZE) {
                return StatusCode::InvalidArgument;
            }

            const uptr native = _beginthreadex(
                nullptr,
                static_cast<unsigned>(stack_size) + FAULT_STACK_SIZE,
                &thread_main,
                const_cast<Thread*>(&thread),
                STACK_SIZE_PARAM_IS_A_RESERVATION,
                nullptr
            );
            if (native == 0) {
                return fail_native("Thread creation", GetLastError());
            }

            out_native = native;
            return StatusCode::Ok;
        }

        void join_thread(uptr native) noexcept {
            const auto handle = reinterpret_cast<HANDLE>(native);
            WG_VERIFY(GetThreadId(handle) != GetCurrentThreadId(), "A thread cannot join itself");
            const DWORD result = WaitForSingleObject(handle, INFINITE);
            WG_VERIFY(result == WAIT_OBJECT_0);
            CloseHandle(handle);
        }

        void set_current_thread_name(StringView name) noexcept {
            wchar_t buffer[Thread::MAX_NAME_SIZE + 1];
            if (to_wide(name, buffer)) {
                SetThreadDescription(GetCurrentThread(), buffer);
            }
        }

        bool set_current_thread_priority(ThreadPriority priority) noexcept {
            int value = THREAD_PRIORITY_NORMAL;
            switch (priority) {
                case ThreadPriority::Low:
                    value = THREAD_PRIORITY_BELOW_NORMAL;
                    break;
                case ThreadPriority::Normal:
                    return true;
                case ThreadPriority::High:
                    value = THREAD_PRIORITY_HIGHEST;
                    break;
                case ThreadPriority::Realtime:
                    value = THREAD_PRIORITY_TIME_CRITICAL;
                    break;
            }

            return SetThreadPriority(GetCurrentThread(), value) != 0;
        }

    } // namespace native

} // namespace wmoge::platform
