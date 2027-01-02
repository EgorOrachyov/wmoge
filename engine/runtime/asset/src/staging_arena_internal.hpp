// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::asset::detail {

    /** @brief Fixed memory for data on its way from disk. Finds the first gap among a small number of ranges. */
    class StagingArena {
    public:
        static constexpr usize ALIGNMENT = 64;

        explicit StagingArena(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_ranges(allocator) {}
        ~StagingArena() { m_allocator.deallocate(m_memory); }

        [[nodiscard]] Status initialize(usize size, usize max_ranges) noexcept;

        /** @brief Return an aligned range, or an empty one if no gap is large enough now. */
        [[nodiscard]] Span<byte> try_allocate(usize size) noexcept;
        void release(Span<byte> memory) noexcept;

        [[nodiscard]] usize capacity() const noexcept { return m_size; }
        [[nodiscard]] usize used() const noexcept { return m_used; }

    private:
        struct Range {
            usize offset = 0;
            usize size   = 0;
        };

    private:
        Allocator&   m_allocator;
        Array<Range> m_ranges; ///< Used ranges sorted by offset.
        byte*        m_memory = nullptr;
        usize        m_size   = 0;
        usize        m_used   = 0;
    };

} // namespace wmoge::asset::detail
