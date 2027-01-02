// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_host_allocator_internal.hpp"

#include <wmoge/core/types.hpp>

#include <algorithm>
#include <bit>
#include <cstring>

namespace wmoge::rhi_vulkan {

    namespace {

        /** @brief Stored directly before each block, because reallocation needs the old size. */
        struct Header {
            usize size   = 0;
            usize offset = 0; ///< From the start of the engine allocation to the block.
        };

        [[nodiscard]] Header read_header(const void* memory) noexcept {
            Header header;
            std::memcpy(&header, static_cast<const byte*>(memory) - sizeof(Header), sizeof(Header));
            return header;
        }

        void* VKAPI_PTR allocate(void* user_data, size_t size, size_t alignment, VkSystemAllocationScope scope) {
            return static_cast<VulkanHostAllocator*>(user_data)->allocate(size, alignment, scope);
        }

        void VKAPI_PTR release(void* user_data, void* memory) {
            static_cast<VulkanHostAllocator*>(user_data)->release(memory);
        }

        void* VKAPI_PTR
        reallocate(void* user_data, void* original, size_t size, size_t alignment, VkSystemAllocationScope scope) {
            auto& allocator = *static_cast<VulkanHostAllocator*>(user_data);
            if (size == 0) {
                allocator.release(original);
                return nullptr;
            }

            void* const memory = allocator.allocate(size, alignment, scope);
            if (memory && original) {
                std::memcpy(memory, original, std::min(size, read_header(original).size));
                allocator.release(original);
            }

            return memory;
        }

    } // namespace

    VulkanHostAllocator::VulkanHostAllocator(Allocator& allocator) noexcept
        : m_allocator(allocator) {
        m_callbacks.pUserData       = this;
        m_callbacks.pfnAllocation   = rhi_vulkan::allocate;
        m_callbacks.pfnReallocation = reallocate;
        m_callbacks.pfnFree         = rhi_vulkan::release;
    }

    void* VulkanHostAllocator::allocate(usize size, usize alignment, VkSystemAllocationScope scope) noexcept {
        if (size == 0) {
            return nullptr;
        }

        alignment          = std::max(alignment, alignof(Header));
        const usize offset = (sizeof(Header) + alignment - 1) & ~(alignment - 1);
        if (size > static_cast<usize>(-1) - offset) {
            return nullptr;
        }

        byte* start = nullptr;
        if (scope == VK_SYSTEM_ALLOCATION_SCOPE_COMMAND && alignment <= SLOT_ALIGNMENT && size + offset <= SLOT_SIZE) {
            start = acquire_slot();
        }

        if (!start) {
            start =
                static_cast<byte*>(m_allocator.try_allocate(size + offset, alignment, WG_ALLOC_META("vulkan driver")));
        }

        if (!start) {
            return nullptr;
        }

        byte* const  memory = start + offset;
        const Header header{.size = size, .offset = offset};
        std::memcpy(memory - sizeof(Header), &header, sizeof(Header));
        return memory;
    }

    void VulkanHostAllocator::release(void* memory) noexcept {
        if (!memory) {
            return;
        }

        byte* const start    = static_cast<byte*>(memory) - read_header(memory).offset;
        const uptr  position = reinterpret_cast<uptr>(start) - reinterpret_cast<uptr>(m_slots);
        if (position < sizeof(m_slots)) {
            m_used_slots.fetch_and(~(u64{1} << (position / SLOT_SIZE)), std::memory_order_release);
        } else {
            m_allocator.deallocate(start);
        }
    }

    byte* VulkanHostAllocator::acquire_slot() noexcept {
        u64 used = m_used_slots.load(std::memory_order_relaxed);
        while (used != ~u64{0}) {
            const int slot = std::countr_one(used);
            if (m_used_slots.compare_exchange_weak(used, used | (u64{1} << slot), std::memory_order_acquire)) {
                return m_slots + static_cast<usize>(slot) * SLOT_SIZE;
            }
        }

        return nullptr;
    }

} // namespace wmoge::rhi_vulkan
