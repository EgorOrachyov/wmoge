// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/handle.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/render/render_types.hpp>

#include <mutex>

namespace wmoge::render::detail {

    /** @brief Return the slot of a handle. It selects entries in the tables of the scene and the GPU. */
    template<typename T>
    [[nodiscard]] constexpr u32 get_index(Handle<T> handle) noexcept {
        return static_cast<u32>(handle.hash());
    }

    /**
     * @brief Handles of one kind of scene object, kept apart from the data that rendering reads.
     * Simulation reserves them. Rendering releases them after the removal was applied.
     */
    class HandleTable {
    public:
        explicit HandleTable(Allocator& allocator) noexcept
            : m_slots(allocator) {}

        Status initialize(u32 capacity) noexcept {
            return m_slots.try_reserve(capacity, WG_ALLOC_META("render handles"));
        }

        /** @brief Return null if no slot is free. */
        [[nodiscard]] InstanceHandle reserve() noexcept {
            const std::lock_guard lock(m_mutex);
            return m_slots.try_emplace();
        }

        void release(InstanceHandle handle) noexcept {
            const std::lock_guard lock(m_mutex);
            m_slots.destroy(handle);
        }

        [[nodiscard]] bool is_valid(InstanceHandle handle) const noexcept {
            const std::lock_guard lock(m_mutex);
            return m_slots.is_valid(handle);
        }

    private:
        struct Slot {};

        mutable std::mutex          m_mutex;
        BoundedPool<Slot, Instance> m_slots;
    };

} // namespace wmoge::render::detail
