// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_surface_internal.hpp"

#include <objc/message.h>
#include <objc/runtime.h>
#include <vulkan/vulkan_metal.h>

namespace wmoge::rhi_vulkan {

    namespace {

        template<typename Result, typename... Args>
        Result send(void* object, const char* selector, Args... args) noexcept {
            return reinterpret_cast<Result (*)(void*, SEL, Args...)>(objc_msgSend)(
                object,
                sel_registerName(selector),
                args...
            );
        }

    } // namespace

    Span<const char* const> get_surface_extensions() noexcept {
        static constexpr const char* EXTENSIONS[] = {VK_EXT_METAL_SURFACE_EXTENSION_NAME};
        return EXTENSIONS;
    }

    bool can_present(VkInstance, VkPhysicalDevice, u32) noexcept {
        return true; // Metal has no query, because every GPU can present.
    }

    VkResult create_surface(
        VkInstance                   instance,
        const rhi::SurfaceDesc&      desc,
        const VkAllocationCallbacks* callbacks,
        VkSurfaceKHR&                surface
    ) noexcept {
        const auto create =
            reinterpret_cast<PFN_vkCreateMetalSurfaceEXT>(vkGetInstanceProcAddr(instance, "vkCreateMetalSurfaceEXT"));
        if (desc.kind != rhi::SurfaceKind::Cocoa || !create) {
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }

        // The view keeps the layer alive.
        void* const window = reinterpret_cast<void*>(static_cast<uptr>(desc.window));
        void* const view   = send<void*>(window, "contentView");
        void* const layer  = send<void*>(reinterpret_cast<void*>(objc_getClass("CAMetalLayer")), "layer");
        if (!view || !layer) {
            return VK_ERROR_INITIALIZATION_FAILED;
        }

        send<void>(layer, "setContentsScale:", send<double>(window, "backingScaleFactor"));
        send<void>(view, "setLayer:", layer);
        send<void>(view, "setWantsLayer:", true);

        const VkMetalSurfaceCreateInfoEXT info{
            .sType  = VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT,
            .pNext  = nullptr,
            .flags  = 0,
            .pLayer = static_cast<CAMetalLayer*>(layer),
        };
        return create(instance, &info, callbacks, &surface);
    }

} // namespace wmoge::rhi_vulkan
