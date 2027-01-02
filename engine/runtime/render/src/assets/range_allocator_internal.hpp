// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::render::detail {

    /** @brief Hands out ranges of a large buffer. Suits rare changes, because each call searches the free ranges. */
    class RangeAllocator {
    public:
        static constexpr u32 NO_RANGE = 0xFFFF'FFFF;

        explicit RangeAllocator(Allocator& allocator) noexcept
            : m_free(allocator) {}

        /** @brief Reserve memory for the given number of ranges in use. */
        Status initialize(u32 size, u32 max_ranges) noexcept;

        /** @brief Return the start of the smallest free range that fits, or NO_RANGE. */
        [[nodiscard]] u32 allocate(u32 size) noexcept;
        void free(u32 start, u32 size) noexcept;

        [[nodiscard]] u32 get_used() const noexcept { return m_used; }

    private:
        struct Range {
            u32 start = 0;
            u32 size  = 0;
        };

        Array<Range> m_free; ///< Sorted by start, without neighbors that touch.
        u32          m_max_ranges = 0;
        u32          m_count      = 0;
        u32          m_used       = 0;
    };

} // namespace wmoge::render::detail
