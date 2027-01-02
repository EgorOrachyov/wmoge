// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_info.hpp>

#include <wmoge/core/format.hpp>
#include <wmoge/core/string_view.hpp>

#include <charconv>

#include <fcntl.h>
#include <unistd.h>

namespace wmoge::platform {

    namespace {

        /** @brief Read the number that starts a small system file. Return the fallback if it is absent. */
        u32 read_number(u32 processor, StringView file, u32 fallback) noexcept {
            const auto path = format<128>("/sys/devices/system/cpu/cpu{}/{}", processor, file);
            const int  fd   = open(path.c_str(), O_RDONLY | O_CLOEXEC);
            if (fd < 0) {
                return fallback;
            }

            char       buffer[32];
            const auto size = read(fd, buffer, sizeof(buffer));
            close(fd);

            u32 value = fallback;
            if (size > 0) {
                std::from_chars(buffer, buffer + size, value);
            }

            return value;
        }

        void count_cores(SystemInfo& info, u32 configured_count) noexcept {
            constexpr u32 MISSING = ~u32{0};

            u32 physical_count    = 0;
            u32 performance_count = 0;
            u32 best_capacity     = 0;
            for (u32 processor = 0; processor < configured_count; ++processor) {
                // The first sibling represents its core. Offline processors have no topology.
                if (read_number(processor, "topology/thread_siblings_list", MISSING) != processor) {
                    continue;
                }

                ++physical_count;
                const u32 capacity = read_number(processor, "cpu_capacity", 0);
                if (capacity > best_capacity) {
                    best_capacity     = capacity;
                    performance_count = 0;
                }

                performance_count += capacity == best_capacity ? 1 : 0;
            }

            if (physical_count != 0) {
                info.physical_core_count    = physical_count;
                info.performance_core_count = performance_count;
            }
        }

        u32 get_count(int name) noexcept {
            const long count = sysconf(name);
            return count > 0 ? static_cast<u32>(count) : 1;
        }

    } // namespace

    SystemInfo get_system_info() noexcept {
        SystemInfo info;
        info.logical_core_count     = get_count(_SC_NPROCESSORS_ONLN);
        info.physical_core_count    = info.logical_core_count;
        info.performance_core_count = info.logical_core_count;
        count_cores(info, get_count(_SC_NPROCESSORS_CONF));

        const long pages     = sysconf(_SC_PHYS_PAGES);
        const long page_size = sysconf(_SC_PAGESIZE);
        if (pages > 0 && page_size > 0) {
            info.total_memory = static_cast<u64>(pages) * static_cast<u64>(page_size);
        }

        return info;
    }

} // namespace wmoge::platform
