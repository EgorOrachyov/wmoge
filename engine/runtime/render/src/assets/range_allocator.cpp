// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "range_allocator_internal.hpp"

#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    Status RangeAllocator::initialize(u32 size, u32 max_ranges) noexcept {
        // There is at most one free range between two used ones and one at each end.
        WG_TRY(m_free.try_reserve(usize{max_ranges} + 1, WG_ALLOC_META("render ranges")));
        m_free.push_back({.start = 0, .size = size});
        m_max_ranges = max_ranges;
        return StatusCode::Ok;
    }

    u32 RangeAllocator::allocate(u32 size) noexcept {
        WG_VERIFY(size > 0);
        Range* best = nullptr;
        for (Range& range : m_free) {
            if (range.size >= size && (best == nullptr || range.size < best->size)) {
                best = &range;
            }
        }

        if (best == nullptr || m_count == m_max_ranges) {
            return NO_RANGE;
        }

        const u32 start = best->start;
        best->start += size;
        best->size -= size;
        if (best->size == 0) {
            std::move(best + 1, m_free.end(), best);
            m_free.pop_back();
        }

        m_used += size;
        ++m_count;
        return start;
    }

    void RangeAllocator::free(u32 start, u32 size) noexcept {
        Range* const next = std::lower_bound(m_free.begin(), m_free.end(), start, [](const Range& range, u32 value) {
            return range.start < value;
        });
        WG_VERIFY(next == m_free.end() || start + size <= next->start);
        m_used -= size;
        --m_count;

        const bool touches_next     = next != m_free.end() && start + size == next->start;
        const bool touches_previous = next != m_free.begin() && (next - 1)->start + (next - 1)->size == start;
        if (touches_previous) {
            (next - 1)->size += size;
            if (touches_next) {
                (next - 1)->size += next->size;
                std::move(next + 1, m_free.end(), next);
                m_free.pop_back();
            }
        } else if (touches_next) {
            next->start = start;
            next->size += size;
        } else {
            const auto position = next - m_free.begin();
            m_free.push_back({});
            std::move_backward(m_free.begin() + position, m_free.end() - 1, m_free.end());
            m_free[static_cast<usize>(position)] = {.start = start, .size = size};
        }
    }

} // namespace wmoge::render::detail
