// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "staging_arena_internal.hpp"

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::asset::detail {

    Status StagingArena::initialize(usize size, usize max_ranges) noexcept {
        size = size / ALIGNMENT * ALIGNMENT;
        if (!size) {
            return StatusCode::InvalidArgument;
        }

        WG_TRY(m_ranges.try_reserve(max_ranges, WG_ALLOC_META("asset staging ranges")));
        m_memory = static_cast<byte*>(m_allocator.try_allocate(size, ALIGNMENT, WG_ALLOC_META("asset staging")));
        m_size   = m_memory ? size : 0;
        return m_memory ? StatusCode::Ok : StatusCode::OutOfMemory;
    }

    Span<byte> StagingArena::try_allocate(usize size) noexcept {
        if (!size || size > m_size || m_ranges.full()) {
            return {};
        }

        const usize needed = (size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
        usize       offset = 0;
        usize       index  = 0;
        for (; index < m_ranges.size() && m_ranges[index].offset - offset < needed; ++index) {
            offset = m_ranges[index].offset + m_ranges[index].size;
        }

        if (needed > m_size - offset) {
            return {};
        }

        m_ranges.push_back({.offset = offset, .size = needed});
        std::rotate(m_ranges.begin() + index, m_ranges.end() - 1, m_ranges.end());
        m_used += needed;
        return {m_memory + offset, size};
    }

    void StagingArena::release(Span<byte> memory) noexcept {
        if (memory.empty()) {
            return;
        }

        const auto offset = static_cast<usize>(memory.data() - m_memory);
        const auto it     = std::ranges::lower_bound(m_ranges, offset, {}, &Range::offset);
        WG_VERIFY(it != m_ranges.end() && it->offset == offset);
        m_used -= it->size;
        m_ranges.remove_at(static_cast<usize>(it - m_ranges.begin()));
    }

} // namespace wmoge::asset::detail
