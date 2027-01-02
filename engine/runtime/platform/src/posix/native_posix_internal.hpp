// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

#include <signal.h>

namespace wmoge::platform::native {

    /** @brief Signal stack for reporting the overflow of the ordinary one. */
    inline constexpr usize FAULT_STACK_SIZE = 64 * 1024;

    void use_fault_stack(byte* stack) noexcept;

    /** @brief Registers at the time of a fault. */
    struct FaultContext {
        u64 instruction = 0;
        u64 stack       = 0;
    };

    /** @brief Read the context argument of a signal handler. */
    FaultContext get_fault_context(const void* context) noexcept;

} // namespace wmoge::platform::native
