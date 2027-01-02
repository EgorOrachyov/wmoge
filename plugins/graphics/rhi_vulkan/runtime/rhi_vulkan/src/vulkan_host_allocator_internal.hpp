// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_native_internal.hpp"

#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/types.hpp>

#include <atomic>

namespace wmoge::rhi_vulkan {

    /**
     * @brief Routes CPU allocations of the driver and VMA through an engine allocator. Any thread.
     * Drivers also allocate a few bytes inside single calls of every frame. These come from fixed slots, so that
     * steady frames leave the engine heap alone.
     */
    class VulkanHostAllocator {
    public:
        explicit VulkanHostAllocator(Allocator& allocator) noexcept;

        VulkanHostAllocator(const VulkanHostAllocator&)            = delete;
        VulkanHostAllocator& operator=(const VulkanHostAllocator&) = delete;

        [[nodiscard]] const VkAllocationCallbacks* get_callbacks() const noexcept { return &m_callbacks; }

        [[nodiscard]] void* allocate(usize size, usize alignment, VkSystemAllocationScope scope) noexcept;
        void release(void* memory) noexcept;

    private:
        static constexpr usize SLOT_COUNT     = 64;
        static constexpr usize SLOT_SIZE      = 256;
        static constexpr usize SLOT_ALIGNMENT = 64;

        /** @brief Return null if all slots are in use. */
        [[nodiscard]] byte* acquire_slot() noexcept;

    private:
        Allocator&            m_allocator;
        VkAllocationCallbacks m_callbacks{};
        std::atomic<u64>      m_used_slots{0}; ///< One bit per slot.
        alignas(SLOT_ALIGNMENT) byte m_slots[SLOT_COUNT * SLOT_SIZE];
    };

} // namespace wmoge::rhi_vulkan
