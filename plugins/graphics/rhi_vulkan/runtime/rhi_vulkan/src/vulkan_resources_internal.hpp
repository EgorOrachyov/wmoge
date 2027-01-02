// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_native_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/backend/command_checker.hpp>
#include <wmoge/rhi/backend/pipeline_layout.hpp>
#include <wmoge/rhi/backend/resource_name.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/swapchain.hpp>

#include <array>

namespace wmoge::rhi_vulkan {

    inline constexpr u32 MAX_FRAMES_IN_FLIGHT = 3;

    struct VulkanBuffer {
        rhi::backend::ResourceName name;
        VkBuffer                   handle     = VK_NULL_HANDLE;
        VmaAllocation              allocation = VK_NULL_HANDLE;
        u64                        size       = 0;
        u64                        charge     = 0; ///< Bytes counted against the budget.
        Flags<rhi::BufferUsage>    usage;
        rhi::MemoryKind            memory = rhi::MemoryKind::GpuOnly;
        byte*                      data   = nullptr;
    };

    struct VulkanTexture {
        rhi::backend::ResourceName name;
        rhi::TextureDesc           desc; ///< Without its name.
        VkImage                    handle     = VK_NULL_HANDLE;
        VmaAllocation              allocation = VK_NULL_HANDLE; ///< Null for swapchain images.
        u64                        charge     = 0;

        /**
         * One layout for all read states, because the descriptors in the bindless table name it once and for all.
         * General for textures that are both sampled and copied from, since no other layout allows that combination.
         */
        VkImageLayout          read_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        rhi::TextureViewHandle default_view;
        rhi::TextureViewHandle first_view; ///< Most recent view of the list.
        bool                   is_swapchain = false;
    };

    /** @brief Native views of one range. They are equal if a single view serves both uses. */
    struct NativeViews {
        VkImageView sampled = VK_NULL_HANDLE; ///< Without the stencil aspect.
        VkImageView target  = VK_NULL_HANDLE; ///< First mip for attachments and shader writes.
    };

    struct VulkanTextureView {
        rhi::TextureHandle     texture;
        rhi::TextureRange      range; ///< Resolved.
        NativeViews            native;
        VkImageLayout          read_layout   = VK_IMAGE_LAYOUT_UNDEFINED;
        u32                    sampled_index = 0;
        rhi::TextureViewHandle previous;
        rhi::TextureViewHandle next;
    };

    struct VulkanSampler {
        rhi::backend::ResourceName name;
        VkSampler                  handle = VK_NULL_HANDLE;
        u32                        index  = 0;
    };

    struct VulkanShader {
        static constexpr usize MAX_ENTRY_POINT_SIZE = 63;

        rhi::backend::ResourceName        name;
        rhi::ShaderStage                  stage = rhi::ShaderStage::Vertex;
        rhi::backend::PipelineLayout      layout;
        VkShaderModule                    handle = VK_NULL_HANDLE;
        FixedString<MAX_ENTRY_POINT_SIZE> entry_point;
    };

    /** @brief Shared native layouts, owned by VulkanLayoutCache. */
    struct NativeLayout {
        VkPipelineLayout                                           pipeline = VK_NULL_HANDLE;
        std::array<VkDescriptorSetLayout, rhi::RESOURCE_SET_COUNT> sets{};
    };

    struct VulkanPipeline {
        rhi::backend::ResourceName name;
        rhi::backend::PipelineInfo info;
        VkPipeline                 handle = VK_NULL_HANDLE;
        NativeLayout               layout;
    };

    struct VulkanSwapchain {
        static constexpr usize MAX_IMAGES = 16;

        rhi::backend::ResourceName                    name;
        rhi::SwapchainInfo                            info;
        rhi::SurfaceDesc                              surface_desc; ///< Recreates a lost surface.
        VkSurfaceKHR                                  surface = VK_NULL_HANDLE;
        VkSwapchainKHR                                handle  = VK_NULL_HANDLE; ///< Null while the window has no area.
        rhi::PresentMode                              requested_mode = rhi::PresentMode::VSync;
        FixedArray<rhi::TextureHandle, MAX_IMAGES>    images;
        FixedArray<VkSemaphore, MAX_IMAGES>           present_semaphores; ///< Signaled before presentation, per image.
        std::array<VkSemaphore, MAX_FRAMES_IN_FLIGHT> acquire_semaphores{};
        u32                                           image_index  = 0;
        VkSemaphore                                   pending_wait = VK_NULL_HANDLE; ///< Until work has waited for it.
        bool                                          is_acquired  = false;
        bool                                          is_rendered  = false;    ///< Named by a successful submission.
        bool                                          is_outdated  = false;    ///< No images until a resize succeeds.
        bool                                          is_surface_lost = false; ///< The next resize replaces it.
    };

} // namespace wmoge::rhi_vulkan
