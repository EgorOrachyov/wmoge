// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "crash_handler_internal.hpp"
#include "posix/native_posix_internal.hpp"

#include <wmoge/core/config.hpp>

#include <cerrno>

#include <dlfcn.h>

namespace wmoge::platform::native {

    namespace {

        constexpr int SIGNALS[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
        constexpr int COUNT     = sizeof(SIGNALS) / sizeof(SIGNALS[0]);

        struct sigaction previous_actions[COUNT];
        alignas(16) byte main_fault_stack[FAULT_STACK_SIZE];

        /** @brief An overflow touches the guard page next to the stack pointer. */
        bool is_stack_overflow(u64 address, u64 stack) noexcept {
            constexpr u64 RANGE    = 64 * 1024;
            const u64     distance = address > stack ? address - stack : stack - address;
            return stack != 0 && distance < RANGE;
        }

        StringView describe(int signal, bool is_overflow) noexcept {
            switch (signal) {
                case SIGSEGV:
                case SIGBUS:
                    return is_overflow ? StringView{"stack overflow"} : StringView{"invalid memory access"};
                case SIGILL:
                    return "illegal instruction";
                default:
                    return "arithmetic fault";
            }
        }

        void handle_signal(int signal, siginfo_t* info, void* context) {
            const int          saved_error = errno;
            const FaultContext fault       = get_fault_context(context);
            const u64          address     = reinterpret_cast<uptr>(info->si_addr);
            const bool         is_sent     = info->si_code <= 0 || info->si_code == SI_USER;
            const bool         has_address = !is_sent && (signal == SIGSEGV || signal == SIGBUS);
            const bool         is_overflow = has_address && is_stack_overflow(address, fault.stack);
            report_crash({
                .fault       = describe(signal, is_overflow),
                .code        = static_cast<u64>(signal),
                .instruction = fault.instruction,
                .address     = has_address ? address : 0,
                .has_address = has_address,
            });

            for (int i = 0; i < COUNT; ++i) {
                if (SIGNALS[i] == signal) {
                    sigaction(signal, &previous_actions[i], nullptr);
                }
            }

            // A real fault repeats on return and reaches the previous handling. A sent signal does not.
            if (is_sent) {
                raise(signal);
            }

            errno = saved_error;
        }

    } // namespace

    void use_fault_stack(byte* stack) noexcept {
        stack_t description{};
        description.ss_sp    = stack;
        description.ss_size  = FAULT_STACK_SIZE;
        description.ss_flags = stack != nullptr ? 0 : SS_DISABLE;
        sigaltstack(&description, nullptr);
    }

    u64 install_crash_handler() noexcept {
        use_fault_stack(main_fault_stack);

        struct sigaction action{};
        action.sa_sigaction = &handle_signal;
        action.sa_flags     = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (int i = 0; i < COUNT; ++i) {
            sigaction(SIGNALS[i], &action, &previous_actions[i]);
        }

        Dl_info info{};
        return dladdr(reinterpret_cast<const void*>(&handle_signal), &info) != 0
                   ? reinterpret_cast<uptr>(info.dli_fbase)
                   : 0;
    }

} // namespace wmoge::platform::native
