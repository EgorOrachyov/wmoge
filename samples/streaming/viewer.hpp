// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/platform/window_system.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge {
    namespace di {
        class ServiceContainer;
        class ServiceRegistry;
    } // namespace di

#if WG_ENABLE_NON_RETAIL
    namespace debug_ui {
        class DebugMenu;
    } // namespace debug_ui
#endif

    namespace io {
        class FileSystem;
    } // namespace io

    namespace render {
        class FrameRenderer;
    } // namespace render
} // namespace wmoge

namespace wmoge::streaming {

    /** @brief Draws the world into a window, or without one on a device that has no GPU. */
    class Viewer {
    public:
        explicit Viewer(Allocator& allocator) noexcept
            : m_shaders(allocator) {}

        /** @brief Read the engine shaders and register the services for rendering. */
        Status add_services(di::ServiceRegistry& services, io::FileSystem& files, bool has_window);

        /** @brief Open the window, if wanted, and let meshes and materials load. */
        Status open(di::ServiceContainer& services) noexcept;
        void close() noexcept;

        /** @brief Process events and begin a frame. Return false when the user leaves. */
        [[nodiscard]] Result<bool> begin_frame() noexcept;
        Status end_frame() noexcept;

        [[nodiscard]] bool has_window() const noexcept { return m_has_window; }

    private:
        Array<u64>              m_shaders;
        bool                    m_has_window    = false;
        platform::WindowSystem* m_window_system = nullptr;
        rhi::Device*            m_device        = nullptr;
        render::FrameRenderer*  m_renderer      = nullptr;
        platform::WindowHandle  m_window;
#if WG_ENABLE_NON_RETAIL
        debug_ui::DebugMenu* m_debug_menu = nullptr;
#endif
        rhi::SwapchainHandle m_swapchain;
    };

} // namespace wmoge::streaming
