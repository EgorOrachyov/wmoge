// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/status.hpp>

/** @brief Evaluate a Status or StatusCode once and return the original failure. */
#define WG_TRY(expression)                                                                                             \
    do {                                                                                                               \
        if (const ::wmoge::Status wg_detail_try_status = (expression); wg_detail_try_status.is_error()) {              \
            return wg_detail_try_status;                                                                               \
        }                                                                                                              \
    } while (false)
