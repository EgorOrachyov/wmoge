// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/scratch_allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::jobs {

    namespace detail {

        class Scheduler;
        struct NestedState;
        struct Work;
        struct Worker;

    } // namespace detail

    /** @brief Half-open range of items processed by one chunk. */
    struct ItemRange {
        u32 begin = 0;
        u32 end   = 0;

        [[nodiscard]] constexpr u32 size() const noexcept { return end - begin; }
    };

    /** @brief State of the running chunk. Valid only during the call that receives it. */
    class JobContext {
    public:
        JobContext(const JobContext&)            = delete;
        JobContext& operator=(const JobContext&) = delete;

        [[nodiscard]] ItemRange get_range() const noexcept { return m_range; }
        [[nodiscard]] u32 get_chunk_index() const noexcept { return m_chunk_index; }

        /** @brief Zero on the main thread. Below JobSystem::get_worker_slot_count. */
        [[nodiscard]] u32 get_worker_index() const noexcept { return m_worker_index; }

        /** @brief Temporary memory, reset when this function returns. */
        [[nodiscard]] ScratchAllocator& get_scratch() const noexcept { return m_scratch; }

        /** @brief Whether the owner asked to cancel this background task. Always false in frame jobs. */
        [[nodiscard]] WG_ENGINE_API bool is_cancelled() const noexcept;

        /** @brief Report the failure of a background task and skip its remaining chunks. Fatal in frame jobs. */
        WG_ENGINE_API void fail(Status status) noexcept;

    private:
        friend class NestedJobGroup;
        friend class detail::Scheduler;

        JobContext(
            detail::Worker&      worker,
            detail::Work&        work,
            detail::NestedState* nested,
            ScratchAllocator&    scratch,
            ItemRange            range,
            u32                  chunk_index,
            u32                  worker_index
        ) noexcept
            : m_worker(worker),
              m_work(work),
              m_nested(nested),
              m_scratch(scratch),
              m_range(range),
              m_chunk_index(chunk_index),
              m_worker_index(worker_index) {}

    private:
        detail::Worker&      m_worker;
        detail::Work&        m_work;   ///< Scheduled entry. Nested jobs refer to the entry of their owner.
        detail::NestedState* m_nested; ///< Group that runs this job, null outside of groups.
        ScratchAllocator&    m_scratch;
        ItemRange            m_range;
        u32                  m_chunk_index;
        u32                  m_worker_index;
    };

    using JobFunction = void (*)(JobContext& context, void* data);

} // namespace wmoge::jobs
