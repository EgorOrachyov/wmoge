// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "posix/native_posix_internal.hpp"

#include <wmoge/core/config.hpp>

#include <sys/ucontext.h>

namespace wmoge::platform::native {

    FaultContext get_fault_context(const void* context) noexcept {
        const auto& registers = static_cast<const ucontext_t*>(context)->uc_mcontext->__ss;
#if WG_ARCH_X64
        return {registers.__rip, registers.__rsp};
#else
        return {__darwin_arm_thread_state64_get_pc(registers), __darwin_arm_thread_state64_get_sp(registers)};
#endif
    }

} // namespace wmoge::platform::native
