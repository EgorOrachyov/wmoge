// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

#include <bit>

namespace wmoge::render::detail {

    /**
     * @brief Table with a few material instances for each mesh instance. Space comes in powers of two, so adding and
     * removing objects takes constant time.
     */
    class SlotAllocator {
    public:
        static constexpr u32 NO_BLOCK    = 0xFFFF'FFFF;
        static constexpr u32 CLASS_COUNT = 6; ///< Blocks of 1 to 32 entries.

        explicit SlotAllocator(Allocator& allocator) noexcept
            : m_entries(allocator) {}

        Status initialize(u32 capacity) noexcept {
            if (const Status status = m_entries.try_reserve(capacity, WG_ALLOC_META("render material slots"));
                !status) {
                return status;
            }

            m_entries.resize(capacity);
            return StatusCode::Ok;
        }

        /** @brief Return the first entry, or NO_BLOCK. */
        [[nodiscard]] u32 allocate(u32 count) noexcept {
            const u32 wanted = get_class(count);
            for (u32 i = wanted; i < CLASS_COUNT; ++i) {
                if (m_free[i] != NO_BLOCK) {
                    const u32 block = m_free[i];
                    m_free[i]       = m_entries[block];
                    split(block, i, wanted);
                    return block;
                }
            }

            const u32 size = 1u << wanted;
            if (size > m_entries.size() - m_first_unused) {
                return NO_BLOCK;
            }

            m_first_unused += size;
            return m_first_unused - size;
        }

        void free(u32 block, u32 count) noexcept { push(block, get_class(count)); }

        [[nodiscard]] u32& operator[](u32 entry) noexcept { return m_entries[entry]; }
        [[nodiscard]] Span<const u32> get(u32 block, u32 count) const noexcept {
            return m_entries.as_span().subspan(block, count);
        }

    private:
        [[nodiscard]] static u32 get_class(u32 count) noexcept { return static_cast<u32>(std::bit_width(count - 1)); }

        void push(u32 block, u32 size_class) noexcept {
            m_entries[block]   = m_free[size_class]; // Free blocks form a list in their first entry.
            m_free[size_class] = block;
        }

        /** @brief Return the unused halves of a larger block. */
        void split(u32 block, u32 from, u32 to) noexcept {
            while (from > to) {
                --from;
                push(block + (1u << from), from);
            }
        }

    private:
        Array<u32> m_entries;
        u32        m_free[CLASS_COUNT] = {NO_BLOCK, NO_BLOCK, NO_BLOCK, NO_BLOCK, NO_BLOCK, NO_BLOCK};
        u32        m_first_unused      = 0;
    };

} // namespace wmoge::render::detail
