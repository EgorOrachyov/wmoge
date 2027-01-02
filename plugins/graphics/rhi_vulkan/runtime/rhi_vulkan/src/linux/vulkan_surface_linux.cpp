// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "vulkan_surface_internal.hpp"

#include <X11/Xlib.h>
#include <dlfcn.h>
#include <vulkan/vulkan_wayland.h>
#include <vulkan/vulkan_xlib.h>

namespace wmoge::rhi_vulkan {

    namespace {

        enum class PresentSupport : u8 {
            Unknown, ///< The window system is not running or its library is missing.
            Missing,
            Present,
        };

        /** @brief System library that is only needed for one query, so the plugin does not link it. */
        class SystemLibrary {
        public:
            explicit SystemLibrary(const char* name) noexcept
                : m_handle(dlopen(name, RTLD_NOW | RTLD_LOCAL)) {}
            ~SystemLibrary() {
                if (m_handle) {
                    dlclose(m_handle);
                }
            }

            SystemLibrary(const SystemLibrary&)            = delete;
            SystemLibrary& operator=(const SystemLibrary&) = delete;

            template<typename Function>
            [[nodiscard]] Function find(const char* name) const noexcept {
                return m_handle ? reinterpret_cast<Function>(dlsym(m_handle, name)) : nullptr;
            }

        private:
            void* m_handle;
        };

        [[nodiscard]] PresentSupport query_wayland(VkInstance instance, VkPhysicalDevice adapter, u32 family) noexcept {
            const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceWaylandPresentationSupportKHR>(
                vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceWaylandPresentationSupportKHR")
            );
            const SystemLibrary library("libwayland-client.so.0");
            const auto          connect    = library.find<wl_display* (*)(const char*)>("wl_display_connect");
            const auto          disconnect = library.find<void (*)(wl_display*)>("wl_display_disconnect");
            wl_display* const   display    = query && connect && disconnect ? connect(nullptr) : nullptr;
            if (!display) {
                return PresentSupport::Unknown;
            }

            const bool is_supported = query(adapter, family, display) != VK_FALSE;
            disconnect(display);
            return is_supported ? PresentSupport::Present : PresentSupport::Missing;
        }

        [[nodiscard]] PresentSupport query_x11(VkInstance instance, VkPhysicalDevice adapter, u32 family) noexcept {
            const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceXlibPresentationSupportKHR>(
                vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceXlibPresentationSupportKHR")
            );
            const SystemLibrary library("libX11.so.6");
            const auto          open       = library.find<Display* (*)(const char*)>("XOpenDisplay");
            const auto          close      = library.find<int (*)(Display*)>("XCloseDisplay");
            const auto          get_screen = library.find<int (*)(Display*)>("XDefaultScreen");
            const auto          get_visual = library.find<Visual* (*)(Display*, int)>("XDefaultVisual");
            const auto          get_id     = library.find<VisualID (*)(Visual*)>("XVisualIDFromVisual");
            const bool          has_all    = query && open && close && get_screen && get_visual && get_id;
            Display* const      display    = has_all ? open(nullptr) : nullptr;
            if (!display) {
                return PresentSupport::Unknown;
            }

            const VisualID visual       = get_id(get_visual(display, get_screen(display)));
            const bool     is_supported = query(adapter, family, display, visual) != VK_FALSE;
            close(display);
            return is_supported ? PresentSupport::Present : PresentSupport::Missing;
        }

    } // namespace

    Span<const char* const> get_surface_extensions() noexcept {
        static constexpr const char* EXTENSIONS[] = {
            VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME,
            VK_KHR_XLIB_SURFACE_EXTENSION_NAME,
        };
        return EXTENSIONS;
    }

    bool can_present(VkInstance instance, VkPhysicalDevice adapter, u32 family) noexcept {
        const PresentSupport wayland = query_wayland(instance, adapter, family);
        const PresentSupport x11     = query_x11(instance, adapter, family);
        if (wayland == PresentSupport::Unknown && x11 == PresentSupport::Unknown) {
            return true; // Nothing to ask, so creating the swapchain decides.
        }

        return wayland == PresentSupport::Present || x11 == PresentSupport::Present;
    }

    VkResult create_surface(
        VkInstance                   instance,
        const rhi::SurfaceDesc&      desc,
        const VkAllocationCallbacks* callbacks,
        VkSurfaceKHR&                surface
    ) noexcept {
        if (desc.kind == rhi::SurfaceKind::Wayland) {
            const auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(
                vkGetInstanceProcAddr(instance, "vkCreateWaylandSurfaceKHR")
            );
            if (!create) {
                return VK_ERROR_EXTENSION_NOT_PRESENT;
            }

            const VkWaylandSurfaceCreateInfoKHR info{
                .sType   = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
                .pNext   = nullptr,
                .flags   = 0,
                .display = static_cast<wl_display*>(desc.display),
                .surface = reinterpret_cast<wl_surface*>(static_cast<uptr>(desc.window)),
            };
            return create(instance, &info, callbacks, &surface);
        }

        const auto create =
            reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(vkGetInstanceProcAddr(instance, "vkCreateXlibSurfaceKHR"));
        if (desc.kind != rhi::SurfaceKind::X11 || !create) {
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        }

        const VkXlibSurfaceCreateInfoKHR info{
            .sType  = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
            .pNext  = nullptr,
            .flags  = 0,
            .dpy    = static_cast<Display*>(desc.display),
            .window = static_cast<Window>(desc.window),
        };
        return create(instance, &info, callbacks, &surface);
    }

} // namespace wmoge::rhi_vulkan
