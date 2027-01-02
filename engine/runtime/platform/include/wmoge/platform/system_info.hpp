// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    /** @brief Hardware description. Unknown core counts equal the logical count. */
    struct SystemInfo {
        u32 logical_core_count     = 0; ///< Hardware threads.
        u32 physical_core_count    = 0; ///< Cores of all kinds.
        u32 performance_core_count = 0; ///< Physical cores of the fastest kind.
        u64 total_memory           = 0; ///< Physical memory in bytes, zero if unknown.
    };

    [[nodiscard]] WG_ENGINE_API SystemInfo get_system_info() noexcept;

} // namespace wmoge::platform
