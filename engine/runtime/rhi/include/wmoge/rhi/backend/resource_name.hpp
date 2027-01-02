// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>

#include <algorithm>

namespace wmoge::rhi::backend {

    /** @brief Shortened copy of a debug name for leak reports. */
    class ResourceName {
    public:
        ResourceName() noexcept = default;

        explicit ResourceName([[maybe_unused]] DebugName name) noexcept {
#if WG_ENABLE_NON_RETAIL
            usize size = std::min(name.view().size(), m_text.capacity());
            while (size != 0 && size < name.view().size() && (static_cast<u8>(name.view()[size]) & 0xC0) == 0x80) {
                --size;
            }

            m_text.assign(name.view().substr(0, size));
#endif
        }

        [[nodiscard]] StringView view() const noexcept {
#if WG_ENABLE_NON_RETAIL
            return m_text;
#else
            return "unnamed";
#endif
        }

    private:
#if WG_ENABLE_NON_RETAIL
        FixedString<47> m_text;
#endif
    };

} // namespace wmoge::rhi::backend
