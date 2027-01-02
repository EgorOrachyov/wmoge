// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_info.hpp>

#include <sys/sysctl.h>

namespace wmoge::platform {

    namespace {

        template<typename T>
        T read_value(const char* name, T fallback) noexcept {
            T     value = 0;
            usize size  = sizeof(value);
            return sysctlbyname(name, &value, &size, nullptr, 0) == 0 && size == sizeof(value) && value != 0 ? value
                                                                                                             : fallback;
        }

    } // namespace

    SystemInfo get_system_info() noexcept {
        SystemInfo info;
        info.logical_core_count     = read_value<u32>("hw.logicalcpu", 1);
        info.physical_core_count    = read_value<u32>("hw.physicalcpu", info.logical_core_count);
        info.performance_core_count = read_value<u32>("hw.perflevel0.physicalcpu", info.physical_core_count);
        info.total_memory           = read_value<u64>("hw.memsize", 0);
        return info;
    }

} // namespace wmoge::platform
