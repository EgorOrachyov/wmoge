// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/alignment.hpp>
#include <wmoge/core/containers/pool_base.hpp>
#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/numeric.hpp>
#include <wmoge/core/status.hpp>

#include <algorithm>

namespace wmoge {

    /**
     * @brief Stable slots in one allocation with an exact capacity. Empty until reserved.
     * The allocator must outlive the pool.
     */
    template<typename T, typename Tag = T>
    class BoundedPool final : public detail::PoolBase<T, Tag, BoundedPool<T, Tag>> {
        friend class detail::PoolBase<T, Tag, BoundedPool<T, Tag>>;
        using Info = detail::SlotInfo;

    public:
        explicit BoundedPool(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~BoundedPool() { release(); }

        /** @brief Allocate all slots at once. A pool with slots cannot grow and returns OutOfCapacity. */
        Status try_reserve(usize n, AllocationMeta meta) noexcept {
            if (n <= this->capacity()) {
                return StatusCode::Ok;
            }

            if (this->capacity() != 0 || n > detail::NO_SLOT) {
                return StatusCode::OutOfCapacity;
            }

            usize objects = 0;
            usize offset  = 0;
            usize bytes   = 0;
            if (!try_align_up(n * sizeof(Info), alignof(T), offset) || !try_multiply(n, sizeof(T), objects)
                || !try_add(offset, objects, bytes)) {
                return StatusCode::Overflow;
            }

            auto* storage =
                static_cast<byte*>(m_allocator.try_allocate(bytes, (std::max)(alignof(T), alignof(Info)), meta));
            if (!storage) {
                return StatusCode::OutOfMemory;
            }

            m_infos   = detail::start_storage<Info>(storage, n * sizeof(Info));
            m_objects = detail::start_storage<T>(storage + offset, objects);
            for (usize i = 0; i < n; ++i) {
                std::construct_at(m_infos + i);
            }

            this->add_slots(n);
            return StatusCode::Ok;
        }

        void reserve(usize n, AllocationMeta meta) { WG_VERIFY(try_reserve(n, meta)); }

        /** @brief Destroy all objects and free the slots. Drop old handles, as a later reservation may match them. */
        void release() noexcept {
            this->clear();
            this->remove_slots();
            m_allocator.deallocate(m_infos);
            m_infos   = nullptr;
            m_objects = nullptr;
        }

    private:
        Info& info(u32 i) noexcept { return m_infos[i]; }
        const Info& info(u32 i) const noexcept { return m_infos[i]; }
        T* slot(u32 i) noexcept { return m_objects + i; }
        const T* slot(u32 i) const noexcept { return m_objects + i; }

    private:
        Allocator& m_allocator;
        Info*      m_infos   = nullptr; ///< Start of the allocation.
        T*         m_objects = nullptr; ///< Live only in occupied slots.
    };

} // namespace wmoge
