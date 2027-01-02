// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>

#include <type_traits>

namespace wmoge {

    /** @brief Writable bytes borrowed from an owner that outlives all derived views. */
    struct MemoryBlock {
        byte* data = nullptr; ///< Start of storage. Null is valid only for an empty block.
        usize size = 0;       ///< Extent in bytes.

        constexpr explicit operator bool() const noexcept { return !empty(); }

        [[nodiscard]] constexpr bool empty() const noexcept {
            WG_VERIFY(data != nullptr || size == 0);
            return size == 0;
        }

        [[nodiscard]] constexpr Span<byte> as_span() const noexcept {
            WG_VERIFY(data != nullptr || size == 0);
            return {data, size};
        }

        [[nodiscard]] constexpr MemoryBlock subblock(usize offset, usize length) const noexcept {
            WG_VERIFY(data != nullptr || size == 0);
            WG_VERIFY(offset <= size && length <= size - offset);
            return {offset == 0 ? data : data + offset, length};
        }
    };

    static_assert(
        sizeof(MemoryBlock) == 16 && std::is_standard_layout_v<MemoryBlock> && std::is_trivially_copyable_v<MemoryBlock>
        && std::is_aggregate_v<MemoryBlock>
    );

} // namespace wmoge
