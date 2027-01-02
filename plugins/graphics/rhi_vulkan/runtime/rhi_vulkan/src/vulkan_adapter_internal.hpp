// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_native_internal.hpp"

#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/submission.hpp>

#include <array>

namespace wmoge::rhi_vulkan {

    inline constexpr u32 QUEUE_COUNT = static_cast<u32>(rhi::QueueType::Count);

    /** @brief Linked feature structures for queries and device creation. */
    struct FeatureChain {
        explicit FeatureChain(bool has_mesh_shaders) noexcept;

        FeatureChain(const FeatureChain&)            = delete;
        FeatureChain& operator=(const FeatureChain&) = delete;

        VkPhysicalDeviceFeatures2             base{};
        VkPhysicalDeviceVulkan11Features      vulkan_11{};
        VkPhysicalDeviceVulkan12Features      vulkan_12{};
        VkPhysicalDeviceVulkan13Features      vulkan_13{};
        VkPhysicalDeviceMeshShaderFeaturesEXT mesh{};
    };

    /** @brief A suitable GPU and what the device enables on it. */
    struct VulkanAdapter {
        VkPhysicalDevice             handle = VK_NULL_HANDLE;
        VkPhysicalDeviceProperties   properties{};
        std::array<u32, QUEUE_COUNT> families{}; ///< Indexed by QueueType. Equal to Graphics for missing queues.
        std::array<u32, QUEUE_COUNT> timestamp_bits{};
        u64                          max_buffer_size       = 0;
        u32                          max_mesh_groups       = 0; ///< Zero without mesh shaders.
        bool                         has_mesh_shaders      = false;
        bool                         has_memory_budget     = false;
        bool                         has_portability       = false; ///< Must be enabled where it exists.
        bool                         has_cube_arrays       = false;
        bool                         has_wireframe         = false;
        bool                         has_depth_bias_clamp  = false;
        bool                         has_independent_blend = false;
        bool                         has_untyped_images    = false; ///< Shader writes without a declared format.
        bool                         has_vertex_writes     = false; ///< Writable bindings in vertex shaders.
        bool                         has_query_reset       = false; ///< Resetting queries on the CPU.
    };

    /** @brief Choose the GPU by name, then the first discrete one, then any. Logs what unsuitable ones lack. */
    [[nodiscard]] Result<VulkanAdapter> select_adapter(
        const VolkInstanceTable& table,
        VkInstance               instance,
        const rhi::DeviceDesc&   desc,
        bool                     allows_mesh_shaders,
        Allocator&               allocator
    ) noexcept;

} // namespace wmoge::rhi_vulkan
