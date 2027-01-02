// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::rhi_vulkan {

    /** @brief Destroyed objects that the GPU may still use, in the order of their last frame. */
    template<typename T>
    class VulkanRetireQueue {
    public:
        explicit VulkanRetireQueue(Allocator& allocator) noexcept
            : m_entries(allocator) {}

        Status initialize(u32 capacity, AllocationMeta meta) noexcept { return m_entries.try_reserve(capacity, meta); }

        [[nodiscard]] usize size() const noexcept { return m_entries.size() - m_first; }

        /** @brief Frames never decrease. */
        void push(u64 frame, const T& object) noexcept {
            if (m_entries.full()) {
                compact();
            }

            m_entries.push_back({.frame = frame, .object = object});
        }

        /** @brief Release all objects whose last frame has finished. */
        template<typename Release>
        void release(u64 finished_frame, Release&& release_object) noexcept {
            while (m_first < m_entries.size() && m_entries[m_first].frame <= finished_frame) {
                release_object(m_entries[m_first].object);
                ++m_first;
            }

            if (m_first == m_entries.size()) {
                m_entries.clear();
                m_first = 0;
            }
        }

    private:
        struct Entry {
            u64 frame = 0;
            T   object;
        };

        void compact() noexcept {
            const usize count = size();
            for (usize i = 0; i < count; ++i) {
                m_entries[i] = m_entries[m_first + i];
            }

            while (m_entries.size() > count) {
                m_entries.pop_back();
            }

            m_first = 0;
        }

    private:
        Array<Entry> m_entries;
        usize        m_first = 0;
    };

} // namespace wmoge::rhi_vulkan
