// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_info.hpp>

#include "windows/native_windows_internal.hpp"

namespace wmoge::platform {

    namespace {

        /** @brief Leave the counts unchanged if the OS reports more cores than the buffer holds. */
        void count_cores(SystemInfo& info) noexcept {
            alignas(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX) byte buffer[16 * 1024];

            DWORD size   = sizeof(buffer);
            auto* record = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer);
            if (!GetLogicalProcessorInformationEx(RelationProcessorCore, record, &size)) {
                return;
            }

            u32  physical_count    = 0;
            u32  performance_count = 0;
            BYTE best_class        = 0;
            for (DWORD offset = 0; offset < size; offset += record->Size) {
                record = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer + offset);
                ++physical_count;

                const BYTE efficiency = record->Processor.EfficiencyClass;
                if (efficiency > best_class) {
                    best_class        = efficiency;
                    performance_count = 0;
                }

                performance_count += efficiency == best_class ? 1 : 0;
            }

            info.physical_core_count    = physical_count;
            info.performance_core_count = performance_count;
        }

    } // namespace

    SystemInfo get_system_info() noexcept {
        SystemInfo info;
        info.logical_core_count     = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        info.physical_core_count    = info.logical_core_count;
        info.performance_core_count = info.logical_core_count;
        count_cores(info);

        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        if (GlobalMemoryStatusEx(&memory)) {
            info.total_memory = memory.ullTotalPhys;
        }

        return info;
    }

} // namespace wmoge::platform
