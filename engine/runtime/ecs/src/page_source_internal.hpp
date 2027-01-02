// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::ecs::detail {

    /** @brief Pages of a world. Grows the shared allocator within its limit and budget. Safe on any thread. */
    class PageSource {
    public:
        explicit PageSource(PageAllocator& pages) noexcept;

        [[nodiscard]] PageAllocator& get_allocator() const noexcept { return m_pages; }

        /** @brief Return null if no memory is left. */
        [[nodiscard]] byte* try_acquire() noexcept;

        /** @brief Running out of memory is fatal. */
        [[nodiscard]] byte* acquire() noexcept;

        void release(void* page) noexcept;

        /** @brief Keep pages ready for allocators that do not grow the source, if the budget allows it. */
        void provision_scratch() noexcept;

    private:
        PageAllocator& m_pages;
    };

} // namespace wmoge::ecs::detail
