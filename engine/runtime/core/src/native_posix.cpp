// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "native_internal.hpp"

#include <wmoge/core/string_view.hpp>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <ctime>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#if WG_PLATFORM_MACOS
    #include <pthread.h>
    #include <sys/sysctl.h>
#else
    #include <sys/syscall.h>
#endif

namespace wmoge::native {

    void* allocate(usize bytes) noexcept {
        return std::malloc(bytes);
    }

    void free(void* address) noexcept {
        std::free(address);
    }

    PageInfo page_info() noexcept {
        const auto size  = sysconf(_SC_PAGESIZE);
        const auto bytes = size > 0 ? static_cast<usize>(size) : 0;
        return {bytes, bytes};
    }

    byte* reserve(usize bytes) noexcept {
        void* base = mmap(nullptr, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        return base == MAP_FAILED ? nullptr : static_cast<byte*>(base);
    }

    bool commit(byte* start, usize bytes) noexcept {
        return mprotect(start, bytes, PROT_READ | PROT_WRITE) == 0;
    }

    bool release(byte* start, usize bytes) noexcept {
        return munmap(start, bytes) == 0;
    }

    void emergency_write(const char* text, usize length) noexcept {
        const int saved = errno;

        const int output = open("/dev/tty", O_WRONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        if (output >= 0) {
            const auto written = write(output, text, length);
            static_cast<void>(written);
            close(output);
        }

        errno = saved;
    }

    void sleep_ms(u32 milliseconds) noexcept {
        const timespec duration{
            .tv_sec  = static_cast<time_t>(milliseconds / 1000),
            .tv_nsec = static_cast<long>(milliseconds % 1000) * 1000000,
        };
        nanosleep(&duration, nullptr);
    }

    [[noreturn]] void terminate_immediately() noexcept {
        std::_Exit(EXIT_FAILURE);
    }

#if WG_ENABLE_ASSERTS
    u64 thread_id() noexcept {
    #if WG_PLATFORM_MACOS
        u64 id = 0;
        pthread_threadid_np(nullptr, &id);
        return id;
    #else
        return static_cast<u64>(syscall(SYS_gettid));
    #endif
    }

    static bool debugger_attached() noexcept {
    #if WG_PLATFORM_MACOS
        int        query[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
        kinfo_proc info{};
        usize      size = sizeof(info);
        return sysctl(query, 4, &info, &size, nullptr, 0) == 0 && (info.kp_proc.p_flag & P_TRACED) != 0;
    #else
        const int fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            return false;
        }

        char       buffer[1024];
        const auto count = read(fd, buffer, sizeof(buffer));
        close(fd);
        if (count <= 0) {
            return false;
        }

        const StringView     status{buffer, static_cast<usize>(count)};
        constexpr StringView KEY = "TracerPid:";
        const auto           key = status.find(KEY);
        if (key == StringView::npos) {
            return false;
        }

        const auto digit = status.find_first_not_of(" \t", key + KEY.size());
        return digit != StringView::npos && status[digit] >= '1' && status[digit] <= '9';
    #endif
    }

    void break_if_attached() noexcept {
        if (debugger_attached()) {
            std::raise(SIGTRAP);
        }
    }
#endif

} // namespace wmoge::native
