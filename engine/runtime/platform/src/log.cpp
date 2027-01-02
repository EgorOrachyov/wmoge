// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

namespace wmoge::platform {

    constinit LogCategory LOG_PLATFORM{.name = "platform"};

    Status fail_native(StringView operation, i64 native_error) noexcept {
        WG_LOG_ERROR(LOG_PLATFORM, "{} failed with native error {}", operation, native_error);
        return StatusCode::SystemError;
    }

} // namespace wmoge::platform
