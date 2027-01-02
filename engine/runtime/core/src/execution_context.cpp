// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/execution_context.hpp>

#if WG_ENABLE_NON_RETAIL
namespace wmoge {

    namespace {
        constinit thread_local ExecutionContext current;
    } // namespace

    ExecutionContext get_execution_context() noexcept {
        return current;
    }

    ExecutionScope::ExecutionScope(ExecutionContext context) noexcept
        : m_previous(current) {
        current = context;
    }

    ExecutionScope::~ExecutionScope() {
        current = m_previous;
    }

} // namespace wmoge
#endif
