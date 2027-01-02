// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "posix/native_posix_internal.hpp"

#include <wmoge/core/config.hpp>

#include <ucontext.h>

namespace wmoge::platform::native {

    FaultContext get_fault_context(const void* context) noexcept {
        const auto& registers = static_cast<const ucontext_t*>(context)->uc_mcontext;
#if WG_ARCH_X64
        return {static_cast<u64>(registers.gregs[REG_RIP]), static_cast<u64>(registers.gregs[REG_RSP])};
#else
        return {registers.pc, registers.sp};
#endif
    }

} // namespace wmoge::platform::native
