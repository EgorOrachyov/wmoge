// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_adapter_internal.hpp"
#include "vulkan_host_allocator_internal.hpp"
#include "vulkan_native_internal.hpp"

#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/submission.hpp>

#include <array>
#include <atomic>
#include <concepts>
#include <mutex>

namespace wmoge::rhi_vulkan {

    /** @brief Native instance, device, queues and memory allocator with the shared error handling. */
    class VulkanContext {
    public:
        explicit VulkanContext(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_host_allocator(allocator) {}

        VulkanContext(const VulkanContext&)            = delete;
        VulkanContext& operator=(const VulkanContext&) = delete;

        Status initialize(const rhi::DeviceDesc& desc) noexcept;

        /** @brief Requires that all objects of the device are destroyed. Works after a failed initialization. */
        void shutdown() noexcept;

        [[nodiscard]] const VolkInstanceTable& get_instance_table() const noexcept { return m_instance_table; }
        [[nodiscard]] const VolkDeviceTable& get_table() const noexcept { return m_table; }
        [[nodiscard]] const VkAllocationCallbacks* get_callbacks() const noexcept {
            return m_host_allocator.get_callbacks();
        }
        [[nodiscard]] VkInstance get_instance() const noexcept { return m_instance; }
        [[nodiscard]] VkDevice get_device() const noexcept { return m_device; }
        [[nodiscard]] VmaAllocator get_memory() const noexcept { return m_memory; }
        [[nodiscard]] const VulkanAdapter& get_adapter() const noexcept { return m_adapter; }
        [[nodiscard]] const rhi::DeviceCaps& get_caps() const noexcept { return m_caps; }

        [[nodiscard]] u32 get_family(rhi::QueueType queue) const noexcept {
            return m_adapter.families[static_cast<usize>(queue)];
        }
        [[nodiscard]] VkQueue get_queue(rhi::QueueType queue) const noexcept {
            return m_queues[static_cast<usize>(queue)];
        }

        /** @brief Serializes submission, presentation and swapchain changes. */
        [[nodiscard]] std::mutex& get_queue_mutex() noexcept { return m_queue_mutex; }

        [[nodiscard]] bool is_lost() const noexcept { return m_is_lost.load(std::memory_order_acquire); }

        /** @brief Bytes of GPU memory that the driver currently grants this process. Call once per frame. */
        [[nodiscard]] u64 read_memory_budget(u64 frame) noexcept;

        /** @brief Translate a native result. A device loss is reported once, other unexpected failures each time. */
        Status check(VkResult result, StringView operation) noexcept;

        /** @brief Show the name in validation messages and graphics debuggers. Does nothing in Shipping. */
        void set_name(VkObjectType type, u64 object, StringView name) const noexcept;

        void begin_label(VkCommandBuffer command_buffer, StringView name) const noexcept;
        void end_label(VkCommandBuffer command_buffer) const noexcept;

        /** @brief Record commands, submit them and wait. Only for initialization. */
        template<std::invocable<VkCommandBuffer> Record>
        Status run_commands(rhi::QueueType queue, Record&& record) noexcept {
            VkCommandPool   pool           = VK_NULL_HANDLE;
            VkCommandBuffer command_buffer = VK_NULL_HANDLE;
            Status          status         = begin_commands(queue, pool, command_buffer);
            if (status) {
                record(command_buffer);
                status = finish_commands(queue, command_buffer);
            }

            m_table.vkDestroyCommandPool(m_device, pool, get_callbacks());
            return status;
        }

    private:
        /** @brief Vulkan version of the validation layer, or zero without the layer. */
        [[nodiscard]] u32 read_layer_version() noexcept;
        Status create_instance(const rhi::DeviceDesc& desc) noexcept;
        Status create_device(const rhi::DeviceDesc& desc) noexcept;
        Status create_memory() noexcept;
        void fill_caps() noexcept;

        Status begin_commands(rhi::QueueType queue, VkCommandPool& pool, VkCommandBuffer& command_buffer) noexcept;
        Status finish_commands(rhi::QueueType queue, VkCommandBuffer command_buffer) noexcept;

    private:
        Allocator&                       m_allocator;
        VulkanHostAllocator              m_host_allocator;
        VolkInstanceTable                m_instance_table{};
        VolkDeviceTable                  m_table{};
        VkInstance                       m_instance  = VK_NULL_HANDLE;
        VkDebugUtilsMessengerEXT         m_messenger = VK_NULL_HANDLE;
        VkDevice                         m_device    = VK_NULL_HANDLE;
        VmaAllocator                     m_memory    = VK_NULL_HANDLE;
        VulkanAdapter                    m_adapter;
        rhi::DeviceCaps                  m_caps;
        std::array<VkQueue, QUEUE_COUNT> m_queues{};
        std::mutex                       m_queue_mutex;
        std::atomic<bool>                m_is_lost{false};
        bool                             m_is_loaded           = false;
        bool                             m_has_debug_utils     = false;
        bool                             m_allows_mesh_shaders = true;
    };

    /** @brief Non-dispatchable handles are pointers on all supported platforms. */
    template<typename T>
    [[nodiscard]] u64 to_object(T handle) noexcept {
        return reinterpret_cast<u64>(handle);
    }

} // namespace wmoge::rhi_vulkan
