// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>

namespace wmoge::jobs {

    /** @brief Queue order within one kind of work. */
    enum class Priority : u8 {
        High,
        Normal,
        Low,
    };

} // namespace wmoge::jobs
