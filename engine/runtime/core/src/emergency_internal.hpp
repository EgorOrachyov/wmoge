// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::detail {

    /** @brief Bounded stack message for native output without logging or heap allocation. */
    class EmergencyMessage {
    public:
        void append(StringView text) noexcept;
        void number(u64 value, int base = 10) noexcept;
        void write() noexcept;

    private:
        char  m_buffer[1024];
        usize m_used = 0;
    };

} // namespace wmoge::detail
