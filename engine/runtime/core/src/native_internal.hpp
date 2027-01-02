// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::native {

    void* allocate(usize bytes) noexcept;
    void free(void* address) noexcept;

    struct PageInfo {
        usize size;
        usize granularity;
    };

    PageInfo page_info() noexcept;
    byte* reserve(usize bytes) noexcept;
    bool commit(byte* start, usize bytes) noexcept;
    bool release(byte* start, usize bytes) noexcept;

    // The buffer has a trailing terminator for native debugger output.
    void emergency_write(const char* text, usize length) noexcept;
    void sleep_ms(u32 milliseconds) noexcept;
    [[noreturn]] void terminate_immediately() noexcept;
#if WG_ENABLE_ASSERTS
    u64 thread_id() noexcept;
    void break_if_attached() noexcept;
#endif

} // namespace wmoge::native
