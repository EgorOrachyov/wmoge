// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "viewer.hpp"

#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/debug_menu.hpp>
#include <wmoge/debug_ui/debug_ui_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/render/frame_renderer.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi/uploader.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>
#include <wmoge/runtime/runtime_services.hpp>
#include <wmoge/simulation/simulation_debug_ui.hpp>

namespace wmoge::streaming {

    namespace {

        [[nodiscard]] rhi::SurfaceKind to_surface_kind(platform::NativeWindowKind kind) noexcept {
            switch (kind) {
                case platform::NativeWindowKind::X11:
                    return rhi::SurfaceKind::X11;
                case platform::NativeWindowKind::Wayland:
                    return rhi::SurfaceKind::Wayland;
                case platform::NativeWindowKind::Cocoa:
                    return rhi::SurfaceKind::Cocoa;
                case platform::NativeWindowKind::Win32:
                    break;
            }

            return rhi::SurfaceKind::Win32;
        }

    } // namespace

    Status Viewer::add_services(di::ServiceRegistry& services, io::FileSystem& files, bool has_window) {
        const auto file = files.open("engine:/shaders/engine.wgshaders");
        WG_TRY(file.status());
        const auto size = static_cast<usize>(files.get_size(file.value()));
        WG_TRY(m_shaders.try_reserve(size / sizeof(u64) + 1, WG_ALLOC_META("shader library")));
        m_shaders.resize(size / sizeof(u64) + 1);
        const Span<byte> bytes  = std::as_writable_bytes(m_shaders.as_span()).first(size);
        const Status     status = files.read(file.value(), 0, bytes);
        files.close(file.value());
        WG_TRY(status);

        m_has_window = has_window;
        if (has_window) {
            platform::register_window_system(services, {});
            rhi_vulkan::register_services(services, {.frame_data_size = render::get_frame_data_size({})});
            services.require<platform::WindowSystem>();
        } else {
            rhi::register_null_device(services, {});
        }

        rhi::register_uploader(services, {});
        render::register_services(services, {.shaders = bytes});
        render::register_frame_renderer(services, {});
        services.require<rhi::Device>();
        services.require<render::RenderSystem>();
        services.require<render::FrameRenderer>();
        services.require<asset::LoaderRegistry>();
#if WG_ENABLE_NON_RETAIL
        if (has_window) {
            debug_ui::register_services(services);
            runtime::register_debug_ui(services);
            asset::register_debug_ui(services);
            render::register_debug_ui(services);
            simulation::register_debug_ui(services);
            services.require<debug_ui::DebugMenu>();
        }
#endif

        return StatusCode::Ok;
    }

    Status Viewer::open(di::ServiceContainer& services) noexcept {
        WG_TRY(services.get<render::RenderSystem>().add_loaders(services.get<asset::LoaderRegistry>()));
        m_device   = &services.get<rhi::Device>();
        m_renderer = &services.get<render::FrameRenderer>();
        if (!m_has_window) {
            return StatusCode::Ok;
        }

#if WG_ENABLE_NON_RETAIL
        m_debug_menu = &services.get<debug_ui::DebugMenu>();
#endif
        m_window_system   = &services.get<platform::WindowSystem>();
        const auto window = m_window_system->create_window({.title = "WMOGE streaming", .size = {1280, 720}});
        WG_TRY(window.status());
        m_window = window.value();

        const platform::NativeWindow native    = m_window_system->get_native_window(m_window);
        const platform::WindowSize   size      = m_window_system->get_window_state(m_window).framebuffer_size;
        const auto                   swapchain = m_device->create_swapchain({
            .name    = "main window",
            .surface = {.kind = to_surface_kind(native.kind), .display = native.display, .window = native.window},
            .width   = size.width,
            .height  = size.height,
        });
        WG_TRY(swapchain.status());
        m_swapchain = swapchain.value();
        return m_renderer->open_window(m_swapchain, "deferred"_sid);
    }

    void Viewer::close() noexcept {
        if (m_renderer) {
            m_renderer->close_window();
        }

        if (m_swapchain) {
            m_device->destroy(m_swapchain);
        }

        if (m_window) {
            m_window_system->destroy_window(m_window);
        }
    }

    Result<bool> Viewer::begin_frame() noexcept {
        platform::WindowSize size;
        if (m_has_window) {
            for (const platform::Event& event : m_window_system->pump_events()) {
                if (event.type == platform::EventType::WindowCloseRequested) {
                    return false;
                }

#if WG_ENABLE_NON_RETAIL
                static_cast<void>(m_debug_menu->process(event));
#endif
            }

            const platform::WindowState state = m_window_system->get_window_state(m_window);
            if (!state.is_minimized) {
                size = state.framebuffer_size;
#if WG_ENABLE_NON_RETAIL
                m_debug_menu->set_viewport(size.width, size.height, state.content_scale);
#endif
            }
        }

        const Status status = m_renderer->begin_frame(size.width, size.height);
        if (!status) {
            static_cast<void>(m_renderer->end_frame());
            return status;
        }

        return true;
    }

    Status Viewer::end_frame() noexcept {
        return m_renderer->end_frame();
    }

} // namespace wmoge::streaming
