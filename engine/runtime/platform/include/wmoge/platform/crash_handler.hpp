// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>

namespace wmoge::platform {

    /**
     * @brief Report the first native fault, then let the OS handle it. The process always ends.
     * Call once on the main thread before starting others. Sanitizer builds keep the handlers of the sanitizer.
     */
    WG_ENGINE_API void install_crash_handler() noexcept;

} // namespace wmoge::platform
