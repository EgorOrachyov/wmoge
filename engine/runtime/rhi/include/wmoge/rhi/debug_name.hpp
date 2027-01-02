// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/string_view.hpp>

namespace wmoge::rhi {

    /** @brief Borrowed name for logs and graphics debuggers. Always empty in Shipping. */
    class DebugName {
    public:
        constexpr DebugName() noexcept = default;

        constexpr DebugName(const char* name) noexcept
            : DebugName(StringView(name)) {}

        constexpr DebugName([[maybe_unused]] StringView name) noexcept {
#if WG_ENABLE_NON_RETAIL
            m_name = name;
#endif
        }

        [[nodiscard]] constexpr StringView view() const noexcept {
#if WG_ENABLE_NON_RETAIL
            return m_name;
#else
            return {};
#endif
        }

    private:
#if WG_ENABLE_NON_RETAIL
        StringView m_name;
#endif
    };

} // namespace wmoge::rhi
