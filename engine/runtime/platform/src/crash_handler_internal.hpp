// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    /** @brief Facts about one native fault. */
    struct CrashReport {
        StringView fault;               ///< Static description.
        u64        code        = 0;     ///< Native exception or signal.
        u64        instruction = 0;     ///< Faulting instruction, zero if unknown.
        u64        address     = 0;     ///< Accessed address.
        bool       has_address = false; ///< Whether the fault accessed memory.
    };

    /** @brief Report the first fault of the process. Later threads wait for it with a time limit. */
    void report_crash(const CrashReport& report) noexcept;

    namespace native {

        /** @brief Install the OS handler and return the base of the engine binary. */
        u64 install_crash_handler() noexcept;

    } // namespace native

} // namespace wmoge::platform
