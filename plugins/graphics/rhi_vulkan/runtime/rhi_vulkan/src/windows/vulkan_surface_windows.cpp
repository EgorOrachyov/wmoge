// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_surface_internal.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <vulkan/vulkan_win32.h>

namespace wmoge::rhi_vulkan {

    Span<const char* const> get_surface_extensions() noexcept {
        static constexpr const char* EXTENSIONS[] = {VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        return EXTENSIONS;
    }

    bool can_present(VkInstance instance, VkPhysicalDevice adapter, u32 family) noexcept {
        const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceWin32PresentationSupportKHR>(
            vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceWin32PresentationSupportKHR")
        );
        return query && query(adapter, family);
    }

    VkResult create_surface(
        VkInstance                   instance,
        const rhi::SurfaceDesc&      desc,
        const VkAllocationCallbacks* callbacks,
        VkSurfaceKHR&                surface
    ) noexcept {
        const auto create =
            reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(vkGetInstanceProcAddr(instance, "vkCreateWin32SurfaceKHR"));
        if (desc.kind != rhi::SurfaceKind::Win32 || !create) {
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }

        const VkWin32SurfaceCreateInfoKHR info{
            .sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
            .pNext     = nullptr,
            .flags     = 0,
            .hinstance = static_cast<HINSTANCE>(desc.display),
            .hwnd      = reinterpret_cast<HWND>(static_cast<uptr>(desc.window)),
        };
        return create(instance, &info, callbacks, &surface);
    }

} // namespace wmoge::rhi_vulkan
