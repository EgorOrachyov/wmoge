// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/log.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::platform {

    extern LogCategory LOG_PLATFORM;

    /** @brief Log a refused OS operation once with its native error and return SystemError. */
    Status fail_native(StringView operation, i64 native_error) noexcept;

} // namespace wmoge::platform
