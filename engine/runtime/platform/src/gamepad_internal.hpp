// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/platform/event.hpp>

namespace wmoge::platform {

    /** @brief Find the brand in an SDL identifier, which contains the vendor number as hexadecimal digits. */
    [[nodiscard]] constexpr GamepadBrand get_gamepad_brand(StringView guid) noexcept {
        constexpr usize VENDOR_POSITION = 8;
        // Windows reports devices of the Xbox API as the text "xinput" instead of a vendor.
        if (guid.starts_with("78696e707574")) {
            return GamepadBrand::Xbox;
        }

        const StringView vendor = guid.size() >= VENDOR_POSITION + 4 ? guid.substr(VENDOR_POSITION, 4) : StringView();
        if (vendor == "5e04") {
            return GamepadBrand::Xbox;
        }

        if (vendor == "4c05") {
            return GamepadBrand::PlayStation;
        }

        return vendor == "7e05" ? GamepadBrand::Nintendo : GamepadBrand::Generic;
    }

} // namespace wmoge::platform
