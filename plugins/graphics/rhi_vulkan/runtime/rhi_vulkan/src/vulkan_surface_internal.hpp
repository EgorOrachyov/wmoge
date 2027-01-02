// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "vulkan_native_internal.hpp"

#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/swapchain.hpp>

namespace wmoge::rhi_vulkan {

    /** @brief Instance extensions of all window systems on this platform. Each of them is optional. */
    [[nodiscard]] Span<const char* const> get_surface_extensions() noexcept;

    /** @brief Whether the queue family can present to a window system of this session. Needs no window. */
    [[nodiscard]] bool can_present(VkInstance instance, VkPhysicalDevice adapter, u32 family) noexcept;

    /** @brief Returns VK_ERROR_EXTENSION_NOT_PRESENT for a window system that this platform or driver lacks. */
    [[nodiscard]] VkResult create_surface(
        VkInstance                   instance,
        const rhi::SurfaceDesc&      desc,
        const VkAllocationCallbacks* callbacks,
        VkSurfaceKHR&                surface
    ) noexcept;

} // namespace wmoge::rhi_vulkan
