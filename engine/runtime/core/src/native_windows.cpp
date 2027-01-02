// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "native_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <cstdlib>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace wmoge::native {

    void* allocate(usize bytes) noexcept {
        return HeapAlloc(GetProcessHeap(), 0, bytes);
    }

    void free(void* address) noexcept {
        const auto released = HeapFree(GetProcessHeap(), 0, address);
        WG_VERIFY(released != 0);
    }

    PageInfo page_info() noexcept {
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        return {info.dwPageSize, info.dwAllocationGranularity};
    }

    byte* reserve(usize bytes) noexcept {
        return static_cast<byte*>(VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS));
    }

    bool commit(byte* start, usize bytes) noexcept {
        return VirtualAlloc(start, bytes, MEM_COMMIT, PAGE_READWRITE) != nullptr;
    }

    bool release(byte* start, usize) noexcept {
        return VirtualFree(start, 0, MEM_RELEASE) != 0;
    }

    void emergency_write(const char* text, usize length) noexcept {
        const DWORD saved  = GetLastError();
        const auto  output = GetStdHandle(STD_ERROR_HANDLE);
        // QuickEdit selection can suspend synchronous console writes.
        CONSOLE_SELECTION_INFO selection{};
        DWORD                  written = 0;
        if (GetFileType(output) == FILE_TYPE_CHAR && GetConsoleSelectionInfo(&selection)
            && selection.dwFlags == CONSOLE_NO_SELECTION) {
            WriteConsoleA(output, text, static_cast<DWORD>(length), &written, nullptr);
        }

        if (written == 0 || IsDebuggerPresent()) {
            OutputDebugStringA(text);
        }

        SetLastError(saved);
    }

    void sleep_ms(u32 milliseconds) noexcept {
        Sleep(milliseconds);
    }

    [[noreturn]] void terminate_immediately() noexcept {
        // Skip DLL detach callbacks, which can wait for already stopped threads.
        TerminateProcess(GetCurrentProcess(), EXIT_FAILURE);
        std::_Exit(EXIT_FAILURE);
    }

#if WG_ENABLE_ASSERTS
    u64 thread_id() noexcept {
        return GetCurrentThreadId();
    }

    void break_if_attached() noexcept {
        if (IsDebuggerPresent()) {
            DebugBreak();
        }
    }
#endif

} // namespace wmoge::native
