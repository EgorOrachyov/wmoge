// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_native_internal.hpp"

#include <wmoge/core/flags.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/swapchain.hpp>

namespace wmoge::rhi_vulkan {

    [[nodiscard]] VkFormat to_vulkan(rhi::Format format) noexcept;
    [[nodiscard]] VkCompareOp to_vulkan(rhi::CompareOp op) noexcept;
    [[nodiscard]] VkFilter to_vulkan(rhi::Filter filter) noexcept;
    [[nodiscard]] VkSamplerAddressMode to_vulkan(rhi::AddressMode mode) noexcept;
    [[nodiscard]] VkBorderColor to_vulkan(rhi::BorderColor color) noexcept;
    [[nodiscard]] VkPrimitiveTopology to_vulkan(rhi::Topology topology) noexcept;
    [[nodiscard]] VkCullModeFlags to_vulkan(rhi::CullMode mode) noexcept;
    [[nodiscard]] VkBlendFactor to_vulkan(rhi::BlendFactor factor) noexcept;
    [[nodiscard]] VkBlendOp to_vulkan(rhi::BlendOp op) noexcept;
    [[nodiscard]] VkStencilOp to_vulkan(rhi::StencilOp op) noexcept;
    [[nodiscard]] VkAttachmentLoadOp to_vulkan(rhi::LoadOp op) noexcept;
    [[nodiscard]] VkAttachmentStoreOp to_vulkan(rhi::StoreOp op) noexcept;
    [[nodiscard]] VkDescriptorType to_vulkan(rhi::BindingType type) noexcept;
    [[nodiscard]] VkPresentModeKHR to_vulkan(rhi::PresentMode mode) noexcept;
    [[nodiscard]] VkShaderStageFlagBits to_vulkan(rhi::ShaderStage stage) noexcept;

    [[nodiscard]] VkBufferUsageFlags to_vulkan(Flags<rhi::BufferUsage> usage) noexcept;
    [[nodiscard]] VkImageUsageFlags to_vulkan(Flags<rhi::TextureUsage> usage) noexcept;

    /** @brief Format features that all given usages need. */
    [[nodiscard]] VkFormatFeatureFlags get_required_features(Flags<rhi::TextureUsage> usage) noexcept;

    /** @brief Every aspect of the format. */
    [[nodiscard]] VkImageAspectFlags get_aspects(rhi::Format format) noexcept;

    /** @brief Pipeline stages and memory accesses of a resource state. */
    struct StateAccess {
        VkPipelineStageFlags2 stages = VK_PIPELINE_STAGE_2_NONE;
        VkAccessFlags2        access = VK_ACCESS_2_NONE;
    };

    [[nodiscard]] StateAccess to_access(Flags<rhi::ResourceState> state, Flags<rhi::ShaderStage> stages) noexcept;

    /** @brief The read layout is fixed per texture. See VulkanTexture. */
    [[nodiscard]] VkImageLayout to_layout(Flags<rhi::ResourceState> state, VkImageLayout read_layout) noexcept;

} // namespace wmoge::rhi_vulkan
