// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/string_view.hpp>

namespace wmoge {

    /** @brief Best-effort bounded output of one line for crash handlers. No formatting, locks or shutdown. */
    WG_ENGINE_API void report_emergency(StringView message) noexcept;

} // namespace wmoge
