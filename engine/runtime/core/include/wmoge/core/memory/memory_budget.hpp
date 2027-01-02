// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

namespace wmoge {

    /** @brief Limits on requested backing bytes. Zero means unlimited. */
    struct MemoryBudget {
        usize soft_limit = 0; ///< Diagnostic threshold, rearmed when usage falls back within the limit.
        usize hard_limit = 0; ///< Admission limit enforced in every build.
    };

} // namespace wmoge
