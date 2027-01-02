// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/numeric.hpp>
#include <wmoge/core/types.hpp>

#include <bit>

namespace wmoge {

    [[nodiscard]] constexpr bool is_valid_alignment(usize alignment) noexcept {
        return std::has_single_bit(alignment);
    }

    [[nodiscard]] constexpr bool is_aligned(usize value, usize alignment) noexcept {
        return is_valid_alignment(alignment) && (value & (alignment - 1)) == 0;
    }

    template<typename T>
    [[nodiscard]] inline bool is_aligned(T* ptr, usize alignment) noexcept {
        return is_aligned(reinterpret_cast<uptr>(ptr), alignment);
    }

    [[nodiscard]] constexpr bool try_align_up(usize value, usize alignment, usize& out_value) noexcept {
        usize padded = 0;
        if (!is_valid_alignment(alignment) || !try_add(value, alignment - 1, padded)) {
            return false;
        }
        out_value = padded & ~(alignment - 1);
        return true;
    }

    [[nodiscard]] constexpr bool try_align_down(usize value, usize alignment, usize& out_value) noexcept {
        if (!is_valid_alignment(alignment)) {
            return false;
        }
        out_value = value & ~(alignment - 1);
        return true;
    }

} // namespace wmoge
