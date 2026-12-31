// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/crash_handler.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/platform/window_system.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>
#include <wmoge/shader/shader_library.hpp>
#include <wmoge/triangle/shaders/triangle.generated.hpp>

#include <cstdio>

namespace {

    using namespace wmoge;

    constinit LogCategory LOG_SAMPLE{.name = "sample"};

    class ConsoleSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
            std::fflush(stdout);
        }
    };

    constexpr StringView LIBRARY_PATH = "bin:/shaders/triangle.wgshaders";

    /** @brief Read the library that the build target wmoge_shaders places beside the executable into the storage. */
    Result<Span<const byte>> read_library(Array<u64>& storage) noexcept {
        char       buffer[1024];
        const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
        WG_TRY(folder.status());

        io::FileSystem files;
        WG_TRY(files.initialize({.max_files = 1}));
        WG_TRY(files.add_root({.name = "bin", .folder = folder.value()}));
        const auto file = files.open(LIBRARY_PATH);
        if (!file) {
            WG_LOG_ERROR(LOG_SAMPLE, "Cannot open {}. Build the target wmoge_shaders first", LIBRARY_PATH);
            return file.status();
        }

        const usize size  = static_cast<usize>(files.get_size(file.value()));
        const usize count = size / sizeof(u64) + 1;
        WG_TRY(storage.try_reserve(count, WG_ALLOC_META("shader library")));
        storage.resize(count);
        const Span<byte> bytes  = std::as_writable_bytes(storage.as_span()).first(size);
        const Status     status = files.read(file.value(), 0, bytes);
        files.close(file.value());
        WG_TRY(status);
        return Span<const byte>(bytes);
    }

    /** @brief Draws one triangle into one window. */
    class TriangleSample {
    public:
        TriangleSample(Allocator& allocator, platform::WindowSystem& window_system, rhi::Device& device) noexcept
            : m_allocator(allocator),
              m_window_system(window_system),
              m_device(device) {}

        Status initialize() noexcept {
            const auto window = m_window_system.create_window({.title = "WMOGE triangle", .size = {960, 540}});
            WG_TRY(window.status());
            m_window = window.value();

            const platform::NativeWindow native    = m_window_system.get_native_window(m_window);
            const platform::WindowSize   size      = m_window_system.get_window_state(m_window).framebuffer_size;
            const auto                   swapchain = m_device.create_swapchain({
                .name = "main window",
                .surface =
                    {
                        .kind    = to_surface_kind(native.kind),
                        .display = native.display,
                        .window  = native.window,
                    },
                .width  = size.width,
                .height = size.height,
            });
            WG_TRY(swapchain.status());
            m_swapchain = swapchain.value();
            return create_pipeline();
        }

        /** @brief Return the first failure, or Ok after the window has closed. */
        Status run() noexcept {
            for (;;) {
                const auto events =
                    is_hidden() ? m_window_system.wait_events(std::chrono::seconds(1)) : m_window_system.pump_events();
                for (const platform::Event& event : events) {
                    if (event.type == platform::EventType::WindowCloseRequested) {
                        return StatusCode::Ok;
                    }

                    m_is_outdated = m_is_outdated || event.type == platform::EventType::WindowFramebufferResized;
                }

                if (!is_hidden()) {
                    WG_TRY(render_frame());
                }

                log::flush();
            }
        }

        void shutdown() noexcept {
            if (m_pipeline) {
                m_device.destroy(m_pipeline);
            }

            if (m_swapchain) {
                m_device.destroy(m_swapchain);
            }

            if (m_window) {
                m_window_system.destroy_window(m_window);
            }
        }

    private:
        /** @brief Events change the answer, so ask again after pumping them. */
        [[nodiscard]] bool is_hidden() const noexcept {
            const platform::WindowState state = m_window_system.get_window_state(m_window);
            return state.is_minimized || state.framebuffer_size.width == 0 || state.framebuffer_size.height == 0;
        }

        [[nodiscard]] static rhi::SurfaceKind to_surface_kind(platform::NativeWindowKind kind) noexcept {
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

        Status create_pipeline() noexcept {
            Array<u64> storage(m_allocator);
            const auto bytes = read_library(storage);
            WG_TRY(bytes.status());
            const auto library = shader::ShaderLibrary::open(bytes.value());
            WG_TRY(library.status());
            const auto pass = library.value().find_pass(shaders::triangle::TRIANGLE_PASS);
            WG_TRY(pass.status());
            const shader::format::Variant* const variant = library.value().find_variant(*pass.value());
            if (variant == nullptr) {
                return StatusCode::NotFound;
            }

            const auto vertex =
                m_device.create_shader(library.value().get_shader_desc(*variant, rhi::ShaderStage::Vertex));
            WG_TRY(vertex.status());
            const auto pixel =
                m_device.create_shader(library.value().get_shader_desc(*variant, rhi::ShaderStage::Pixel));
            if (!pixel) {
                m_device.destroy(vertex.value());
                return pixel.status();
            }

            const Status status = create_pipeline(library.value(), *variant, vertex.value(), pixel.value());
            m_device.destroy(vertex.value());
            m_device.destroy(pixel.value());
            return status;
        }

        Status create_pipeline(
            const shader::ShaderLibrary&   library,
            const shader::format::Variant& variant,
            rhi::ShaderHandle              vertex,
            rhi::ShaderHandle              pixel
        ) noexcept {
            const rhi::Format    format = m_device.get_swapchain_info(m_swapchain).format;
            rhi::ColorTargetDesc target;
            const auto           desc = library.make_pipeline_desc(
                {
                    .variant       = &variant,
                    .state         = {},
                    .vertex_shader = vertex,
                    .mesh_shader   = {},
                    .pixel_shader  = pixel,
                    .color_formats = {&format, 1},
                },
                {&target, 1}
            );
            WG_TRY(desc.status());
            const auto pipeline = m_device.create_pipeline(desc.value());
            WG_TRY(pipeline.status());
            m_pipeline = pipeline.value();
            return StatusCode::Ok;
        }

        Status render_frame() noexcept {
            const Status begun  = m_device.begin_frame();
            const Status status = begun ? render_image() : begun;
            m_device.end_frame();
            return status;
        }

        Status render_image() noexcept {
            if (m_is_outdated) {
                const platform::WindowSize size = m_window_system.get_window_state(m_window).framebuffer_size;
                WG_TRY(m_device.resize(m_swapchain, size.width, size.height));
                m_is_outdated = false;
            }

            const auto image = m_device.acquire(m_swapchain);
            WG_TRY(image.status());
            m_is_outdated = image.value().state != rhi::SwapchainState::Ready;
            if (image.value().state == rhi::SwapchainState::Outdated) {
                return StatusCode::Ok;
            }

            const rhi::TextureHandle texture  = image.value().texture;
            rhi::CommandBuffer&      commands = m_device.acquire_command_buffer(rhi::QueueType::Graphics, 0);
            commands.barrier({.texture = texture, .after = rhi::ResourceState::RenderTarget});
            draw(commands, texture);
            commands.barrier(
                {.texture = texture, .before = rhi::ResourceState::RenderTarget, .after = rhi::ResourceState::Present}
            );
            commands.close();

            rhi::CommandBuffer* const command_buffers[] = {&commands};
            const auto point = m_device.submit({.command_buffers = command_buffers, .swapchains = {&m_swapchain, 1}});
            WG_TRY(point.status());
            return m_device.present({&m_swapchain, 1});
        }

        void draw(rhi::CommandBuffer& commands, rhi::TextureHandle texture) noexcept {
            WG_RHI_REGION(commands, "triangle");
            const rhi::SwapchainInfo   info   = m_device.get_swapchain_info(m_swapchain);
            const f32                  width  = static_cast<f32>(info.width);
            const f32                  height = static_cast<f32>(info.height);
            const rhi::ColorAttachment color{
                .view        = m_device.get_default_view(texture),
                .load        = rhi::LoadOp::Clear,
                .clear_color = {0.02f, 0.02f, 0.03f, 1.0f},
            };
            commands.begin_rendering({.colors = {&color, 1}});
            commands.set_viewport({.width = width, .height = height});
            commands.set_scissor({.width = info.width, .height = info.height});
            commands.bind_pipeline(m_pipeline);
            commands.set_root_constants(shaders::triangle::Params{.aspect_ratio = width / height});
            commands.draw(3);
            commands.end_rendering();
        }

    private:
        Allocator&                  m_allocator;
        platform::WindowSystem&     m_window_system;
        rhi::Device&                m_device;
        platform::WindowHandle      m_window;
        rhi::SwapchainHandle        m_swapchain;
        rhi::GraphicsPipelineHandle m_pipeline;
        bool                        m_is_outdated = false;
    };

    Status run_application(Allocator& allocator, MemoryDomainId window_domain, MemoryDomainId device_domain) {
        di::ServiceRegistry registry(allocator);
        WG_TRY(registry.initialize({}));
        platform::register_window_system(registry, {.memory_domain = window_domain});
        rhi_vulkan::register_services(registry, {.memory_domain = device_domain});
        registry.require<platform::WindowSystem>();
        registry.require<rhi::Device>();

        di::ServiceContainer container(allocator);
        WG_TRY(container.construct(registry));
        di::ServiceLifecycle lifecycle(allocator);
        WG_TRY(lifecycle.initialize(registry, container));

        TriangleSample sample(allocator, container.get<platform::WindowSystem>(), container.get<rhi::Device>());
        Status         status = sample.initialize();
        if (status) {
            status = sample.run();
        }

        sample.shutdown();
        return status;
    }

} // namespace

/** Draws a triangle in a resizable window until it is closed. */
int main() {
    platform::install_crash_handler();

    const auto window_domain = memory::register_domain({.name = "windows"});
    const auto device_domain = memory::register_domain({.name = "graphics"});
    if (!window_domain || !device_domain) {
        return 1;
    }

    SystemAllocator allocator;
    ConsoleSink     sink;
    if (!log::initialize({.allocator = allocator, .sink = sink})) {
        return 1;
    }

    const Status status = run_application(allocator, window_domain.value(), device_domain.value());
    if (!status) {
        WG_LOG_ERROR(LOG_SAMPLE, "The sample failed: {}", to_string(status.get_code()));
    }

    log::shutdown();
    return status ? 0 : 1;
}
