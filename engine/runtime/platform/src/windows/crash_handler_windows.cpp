// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "crash_handler_internal.hpp"
#include "windows/native_windows_internal.hpp"

namespace wmoge::platform::native {

    namespace {

        constinit LPTOP_LEVEL_EXCEPTION_FILTER previous_filter = nullptr;

        StringView describe(const EXCEPTION_RECORD& record) noexcept {
            switch (record.ExceptionCode) {
                case EXCEPTION_ACCESS_VIOLATION:
                    switch (record.ExceptionInformation[0]) {
                        case EXCEPTION_READ_FAULT:
                            return "invalid memory read";
                        case EXCEPTION_WRITE_FAULT:
                            return "invalid memory write";
                        default:
                            return "invalid memory execution";
                    }
                case EXCEPTION_IN_PAGE_ERROR:
                    return "failed page read";
                case EXCEPTION_STACK_OVERFLOW:
                    return "stack overflow";
                case EXCEPTION_ILLEGAL_INSTRUCTION:
                case EXCEPTION_PRIV_INSTRUCTION:
                    return "illegal instruction";
                case EXCEPTION_INT_DIVIDE_BY_ZERO:
                    return "integer division by zero";
                case EXCEPTION_INT_OVERFLOW:
                    return "integer overflow";
                default:
                    return "unhandled exception";
            }
        }

        LONG WINAPI handle_exception(EXCEPTION_POINTERS* exception) {
            const EXCEPTION_RECORD& record = *exception->ExceptionRecord;
            const bool              has_address =
                (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || record.ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
                && record.NumberParameters >= 2;
            report_crash({
                .fault       = describe(record),
                .code        = record.ExceptionCode,
                .instruction = reinterpret_cast<uptr>(record.ExceptionAddress),
                .address     = has_address ? record.ExceptionInformation[1] : 0,
                .has_address = has_address,
            });

            SetUnhandledExceptionFilter(previous_filter);
            const LONG result = previous_filter != nullptr ? previous_filter(exception) : EXCEPTION_CONTINUE_SEARCH;
            return result == EXCEPTION_CONTINUE_EXECUTION ? EXCEPTION_CONTINUE_SEARCH : result;
        }

    } // namespace

    u64 install_crash_handler() noexcept {
        reserve_fault_stack();
        previous_filter = SetUnhandledExceptionFilter(&handle_exception);

        HMODULE module = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<const wchar_t*>(&handle_exception),
            &module
        );
        return reinterpret_cast<uptr>(module);
    }

} // namespace wmoge::platform::native
