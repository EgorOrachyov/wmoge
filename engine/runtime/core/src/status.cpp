// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/status.hpp>

#include <magic_enum.hpp>

namespace wmoge {
    StringView to_string(StatusCode code) noexcept {
        const auto name = magic_enum::enum_name(code);
        return name.empty() ? StringView{"Unknown"} : name;
    }
} // namespace wmoge
