// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "page_source_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/ecs/component.hpp>
#include <wmoge/ecs/storage.hpp>

namespace wmoge::ecs::detail {

    PageSource::PageSource(PageAllocator& pages) noexcept
        : m_pages(pages) {
        WG_VERIFY(
            pages.page_size() == CHUNK_SIZE && pages.page_alignment() >= MAX_ALIGNMENT,
            "Worlds need pages of 16 KiB aligned to 64 bytes"
        );
    }

    byte* PageSource::try_acquire() noexcept {
        for (;;) {
            if (const MemoryBlock page = m_pages.try_acquire()) {
                return page.data;
            }

            // Growing in steps keeps the slow operation rare. The rest of the budget may be smaller than a step.
            constexpr usize GROWTH = 64;
            if (!m_pages.provision(GROWTH) && !m_pages.provision(1)) {
                return m_pages.try_acquire().data;
            }
        }
    }

    byte* PageSource::acquire() noexcept {
        byte* page = try_acquire();
        WG_VERIFY(page, "A world ran out of memory for commands or messages");
        return page;
    }

    void PageSource::provision_scratch() noexcept {
        constexpr usize SCRATCH_PAGES = 16;
        const usize     available     = m_pages.available();
        if (available < SCRATCH_PAGES) {
            static_cast<void>(m_pages.provision(SCRATCH_PAGES - available));
        }
    }

    void PageSource::release(void* page) noexcept {
        m_pages.release({static_cast<byte*>(page), CHUNK_SIZE});
    }

} // namespace wmoge::ecs::detail
