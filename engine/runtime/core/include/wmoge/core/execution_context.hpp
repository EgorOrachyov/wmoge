// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>

namespace wmoge {

    /** @brief Diagnostic permissions for the work currently running on this thread. */
    struct ExecutionContext {
        bool allow_heap_allocation = true; ///< Disable for steady-state frame work.
        bool allow_blocking_io     = true; ///< Disable for frame work and latency-sensitive workers.
        bool allow_frame_data      = true; ///< Disable for tasks that run across frames.
    };

#if WG_ENABLE_NON_RETAIL
    [[nodiscard]] WG_ENGINE_API ExecutionContext get_execution_context() noexcept;
#else
    [[nodiscard]] inline constexpr ExecutionContext get_execution_context() noexcept {
        return {};
    }
#endif

    /** @brief Install a thread-local context for one work scope and restore the previous one on exit. */
    class ExecutionScope {
    public:
#if WG_ENABLE_NON_RETAIL
        WG_ENGINE_API explicit ExecutionScope(ExecutionContext context) noexcept;
        WG_ENGINE_API ~ExecutionScope();
#else
        explicit ExecutionScope(ExecutionContext) noexcept {}
#endif
        ExecutionScope(const ExecutionScope&)            = delete;
        ExecutionScope& operator=(const ExecutionScope&) = delete;

#if WG_ENABLE_NON_RETAIL
    private:
        ExecutionContext m_previous;
#endif
    };

} // namespace wmoge
