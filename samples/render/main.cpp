// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/platform/crash_handler.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/platform/window_system.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

    using namespace wmoge;
    using namespace wmoge::render;

    constinit LogCategory LOG_SAMPLE{.name = "sample"};

    class ConsoleSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
            std::fflush(stdout);
        }
    };

    constexpr u32 GRID_SIZE = 48; ///< Objects along one side of the field.

    /** @brief Read the shaders that the build target wmoge_shaders places beside the executable. */
    Result<Span<const byte>> read_shaders(Array<u64>& storage) noexcept {
        char       buffer[1024];
        const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
        WG_TRY(folder.status());

        io::FileSystem files;
        WG_TRY(files.initialize({.max_files = 1}));
        WG_TRY(files.add_root({.name = "bin", .folder = folder.value()}));
        const auto file = files.open("bin:/shaders/engine.wgshaders");
        if (!file) {
            WG_LOG_ERROR(LOG_SAMPLE, "The engine shaders are missing. Build the target wmoge_shaders first");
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

    /** @brief Sphere made of a grid of quads around the Y axis. */
    class SphereMesh {
    public:
        explicit SphereMesh(Allocator& allocator) noexcept
            : m_positions(allocator),
              m_vertices(allocator),
              m_indices(allocator) {}

        [[nodiscard]] Result<Handle<Mesh>> create(RenderSystem& system) noexcept {
            constexpr u32 SIDES[] = {32, 16, 8};
            MeshLodData   lods[std::size(SIDES)];
            SubmeshData   submeshes[std::size(SIDES)];

            // The views into the arrays stay valid, because all memory is reserved first.
            constexpr u32 MAX_COUNT = 4096;
            WG_TRY(m_positions.try_reserve(MAX_COUNT, WG_ALLOC_META("sphere")));
            WG_TRY(m_vertices.try_reserve(MAX_COUNT, WG_ALLOC_META("sphere")));
            WG_TRY(m_indices.try_reserve(MAX_COUNT * 4, WG_ALLOC_META("sphere")));
            for (usize i = 0; i < std::size(SIDES); ++i) {
                const usize first_vertex = m_positions.size();
                const usize first_index  = m_indices.size();
                add_lod(SIDES[i]);
                submeshes[i] = {.index_count = static_cast<u32>(m_indices.size() - first_index)};
                lods[i]      = {
                    .screen_size = i == 0 ? 1.0f : 0.25f / static_cast<f32>(i * i),
                    .positions   = m_positions.as_span().subspan(first_vertex),
                    .attributes  = std::as_bytes(m_vertices.as_span().subspan(first_vertex)),
                    .indices     = m_indices.as_span().subspan(first_index),
                    .submeshes   = {&submeshes[i], 1},
                };
            }

            return system.create_mesh({.bounds = {{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}}, .lods = lods});
        }

    private:
        void add_lod(u32 sides) noexcept {
            const u32 rows = sides / 2;
            for (u32 row = 0; row <= rows; ++row) {
                for (u32 side = 0; side <= sides; ++side) {
                    const f32  u      = static_cast<f32>(side) / static_cast<f32>(sides);
                    const f32  v      = static_cast<f32>(row) / static_cast<f32>(rows);
                    const f32  angle  = u * 6.2831853f;
                    const f32  height = v * 3.1415927f;
                    const f32  radius = std::sin(height);
                    const Vec3 normal(radius * std::cos(angle), std::cos(height), -radius * std::sin(angle));
                    m_positions.push_back(normal);
                    m_vertices.push_back({
                        .normal  = pack_normal(math::normalize(normal)),
                        .tangent = pack_tangent({-std::sin(angle), 0.0f, -std::cos(angle), 1.0f}),
                        .uv      = {u, v},
                    });
                }
            }

            for (u32 row = 0; row < rows; ++row) {
                for (u32 side = 0; side < sides; ++side) {
                    const u32 a = row * (sides + 1) + side;
                    const u32 b = a + sides + 1;
                    for (const u32 index : {a, b, b + 1, a, b + 1, a + 1}) {
                        m_indices.push_back(index);
                    }
                }
            }
        }

    private:
        Array<Vec3>         m_positions;
        Array<PackedVertex> m_vertices;
        Array<u32>          m_indices;
    };

    /** @brief Field of moving spheres. Some of them disappear and return in every frame. */
    class Field {
    public:
        explicit Field(Allocator& allocator) noexcept
            : m_objects(allocator) {}

        Status initialize(RenderSystem& system, Allocator& allocator) noexcept {
            SphereMesh sphere(allocator);
            const auto mesh = sphere.create(system);
            WG_TRY(mesh.status());
            m_mesh = mesh.value();

            const auto opaque = system.create_engine_material({});
            WG_TRY(opaque.status());
            const auto glass = system.create_engine_material({.blend = BlendMode::Transparent});
            WG_TRY(glass.status());
            for (u32 i = 0; i < MATERIAL_COUNT; ++i) {
                const f32  hue      = static_cast<f32>(i) / MATERIAL_COUNT * 6.2831853f;
                const bool is_glass = i == 0;
                const auto instance = system.create_engine_instance(
                    is_glass ? glass.value() : opaque.value(),
                    {
                        .base_color =
                            {0.5f + 0.4f * std::cos(hue),
                             0.5f + 0.4f * std::cos(hue - 2.1f),
                             0.5f + 0.4f * std::cos(hue + 2.1f),
                             is_glass ? 0.4f : 1.0f},
                        .roughness = 0.1f + 0.8f * static_cast<f32>(i) / MATERIAL_COUNT,
                        .metallic  = i % 3 == 1 ? 1.0f : 0.0f,
                    }
                );
                WG_TRY(instance.status());
                m_materials[i] = instance.value();
            }

            WG_TRY(m_objects.try_reserve(GRID_SIZE * GRID_SIZE, WG_ALLOC_META("sample objects")));
            m_objects.resize(GRID_SIZE * GRID_SIZE);
            return StatusCode::Ok;
        }

        /** @brief Fill the packet of one frame. */
        Status update(PacketWriter& writer, f64 seconds, u32 frame) noexcept {
            for (u32 i = 0; i < m_objects.size(); ++i) {
                InstanceHandle& object    = m_objects[i];
                const Affine3   transform = get_transform(i, static_cast<f32>(seconds));
                if (!object) {
                    const auto added = writer.add_instance(
                        {.mesh = m_mesh, .materials = {&m_materials[i * 7 % MATERIAL_COUNT], 1}, .transform = transform}
                    );
                    WG_TRY(added.status());
                    object = added.value();
                } else if ((i + frame) % 1024 == 0) {
                    WG_TRY(writer.remove_instance(object));
                    object = {};
                } else if (i % 4 == 0) {
                    WG_TRY(writer.set_transform(object, transform));
                }
            }

            return StatusCode::Ok;
        }

    private:
        static constexpr u32 MATERIAL_COUNT = 12;

        [[nodiscard]] static Affine3 get_transform(u32 index, f32 seconds) noexcept {
            constexpr f32 DISTANCE = 1.5f;
            constexpr f32 CENTER   = static_cast<f32>(GRID_SIZE) * 0.5f;

            const f32 x      = (static_cast<f32>(index % GRID_SIZE) - CENTER) * DISTANCE;
            const f32 z      = (static_cast<f32>(index / GRID_SIZE) - CENTER) * DISTANCE;
            const f32 height = index % 4 == 0 ? std::sin(seconds * 2.0f + x * 0.3f + z * 0.2f) * 0.5f : 0.0f;
            return math::to_affine({.translation = {x, height, z}, .scale = {0.6f, 0.6f, 0.6f}});
        }

    private:
        Handle<Mesh>             m_mesh;
        Handle<MaterialInstance> m_materials[MATERIAL_COUNT];
        Array<InstanceHandle>    m_objects;
    };

    /** @brief Shows the field in one window. */
    class RenderSample {
    public:
        RenderSample(Allocator& allocator, const di::ServiceContainer& services) noexcept
            : m_allocator(allocator),
              m_window_system(services.get<platform::WindowSystem>()),
              m_device(services.get<rhi::Device>()),
              m_system(services.get<RenderSystem>()),
              m_graph(allocator, m_device),
              m_field(allocator) {}

        Status initialize() noexcept {
            WG_TRY(m_graph.initialize());
            const auto window = m_window_system.create_window({.title = "WMOGE render", .size = {1280, 720}});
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

            const auto renderer = m_system.create_renderer({.target = get_target()});
            WG_TRY(renderer.status());
            m_renderer       = renderer.value();
            const auto scene = m_system.create_scene();
            WG_TRY(scene.status());
            m_scene = &m_system.get_scene(scene.value());
            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(0.4f, -1.0f, -0.6f)), .intensity = 80'000.0f}
            );
            m_scene->get_write_packet().set_environment(
                {.ambient_color = {0.6f, 0.75f, 1.0f}, .ambient_intensity = 4'000.0f}
            );
            return m_field.initialize(m_system, m_allocator);
        }

        /** @brief Return the first failure, or Ok when the user leaves or after the number of frames. */
        Status run(u32 max_frames) noexcept {
            const platform::TimePoint start       = platform::Clock::now();
            platform::TimePoint       last_report = start;
            u32                       last_frame  = 0;
            while (max_frames == 0 || m_frame < max_frames) {
                const auto events =
                    is_hidden() ? m_window_system.wait_events(std::chrono::seconds(1)) : m_window_system.pump_events();
                for (const platform::Event& event : events) {
                    if (event.type == platform::EventType::WindowCloseRequested) {
                        return StatusCode::Ok;
                    }

                    m_is_outdated = m_is_outdated || event.type == platform::EventType::WindowFramebufferResized;
                }

                const platform::TimePoint now = platform::Clock::now();
                m_seconds                     = platform::to_seconds(now - start);
                ++m_frame;
                m_work_start = now;
                WG_TRY(m_field.update(m_scene->get_write_packet().get_writer(), m_seconds, m_frame));
                m_scene->swap_packets();
                WG_TRY(run_frame());

                const f64 elapsed = platform::to_seconds(now - last_report);
                if (elapsed >= 2.0) {
                    const SceneStats stats = m_scene->get_stats();
                    WG_LOG_INFO(
                        LOG_SAMPLE,
                        "{} ms per frame, {} of them on the CPU, {} objects in {} draw groups, {} bytes uploaded",
                        elapsed * 1000.0 / (m_frame - last_frame),
                        m_work_seconds * 1000.0 / (m_frame - last_frame),
                        stats.instance_count,
                        stats.draw_group_count,
                        stats.uploaded_bytes
                    );
                    last_report    = now;
                    last_frame     = m_frame;
                    m_work_seconds = 0.0;
                }

                log::flush();
            }

            return StatusCode::Ok;
        }

        void shutdown() noexcept {
            m_graph.shutdown();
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

        [[nodiscard]] RenderTarget get_target() const noexcept {
            const rhi::SwapchainInfo info = m_device.get_swapchain_info(m_swapchain);
            return {.width = info.width, .height = info.height, .format = info.format};
        }

        /** @brief A hidden window still applies the packet, so no change is lost. */
        Status run_frame() noexcept {
            Status status = m_device.begin_frame();
            if (status) {
                rhi::TextureHandle image;
                status = is_hidden() ? Status() : acquire(image);
                if (status) {
                    status = render(image);
                }
            }

            m_device.end_frame();
            return status;
        }

        /** @brief Return no image if the swapchain needs another frame to recover. */
        Status acquire(rhi::TextureHandle& out_image) noexcept {
            if (m_is_outdated) {
                const platform::WindowSize size = m_window_system.get_window_state(m_window).framebuffer_size;
                WG_TRY(m_device.resize(m_swapchain, size.width, size.height));
                WG_TRY(m_system.get_renderer(m_renderer).set_target(get_target()));
            }

            const auto image = m_device.acquire(m_swapchain);
            WG_TRY(image.status());
            m_is_outdated = image.value().state != rhi::SwapchainState::Ready;
            if (image.value().state != rhi::SwapchainState::Outdated) {
                out_image = image.value().texture;
            }

            return StatusCode::Ok;
        }

        Status render(rhi::TextureHandle image) noexcept {
            m_graph.begin();
            WG_TRY(m_system.begin_frame(m_graph));
            WG_TRY(m_scene->apply(m_scene->get_read_packet(), m_graph));
            if (image) {
                const rdg::TextureRef target = m_graph.import_texture(
                    "backbuffer",
                    image,
                    {.before = rhi::ResourceState::Undefined, .after = rhi::ResourceState::Present}
                );
                WG_TRY(m_system.get_renderer(m_renderer)
                           .render({
                               .graph        = m_graph,
                               .scene        = *m_scene,
                               .target       = target,
                               .camera       = get_camera(),
                               .time         = {.seconds = m_seconds},
                               .post_process = m_post_process,
                           }));
            }

            WG_TRY(m_graph.compile());
            m_graph.record_all(0);
            m_work_seconds += platform::to_seconds(platform::Clock::now() - m_work_start);
            if (!image) {
                return m_graph.submit().status();
            }

            WG_TRY(m_graph.submit({.swapchains = {&m_swapchain, 1}}).status());
            return m_device.present({&m_swapchain, 1});
        }

        /** @brief Circle slowly around the field. */
        [[nodiscard]] Camera get_camera() const noexcept {
            const Quat turn = math::from_axis_angle({0.0f, 1.0f, 0.0f}, static_cast<f32>(m_seconds) * 0.1f);
            const Quat tilt = math::from_axis_angle({1.0f, 0.0f, 0.0f}, -0.4f);
            return {
                .world_from_camera = {math::to_mat3(turn * tilt), math::rotate(turn, Vec3(0.0f, 9.0f, 20.0f))},
                .vertical_fov      = 1.0f,
            };
        }

    private:
        Allocator&              m_allocator;
        platform::WindowSystem& m_window_system;
        rhi::Device&            m_device;
        RenderSystem&           m_system;
        rdg::RenderGraph        m_graph;
        Field                   m_field;
        platform::WindowHandle  m_window;
        rhi::SwapchainHandle    m_swapchain;
        RendererHandle          m_renderer;
        RenderScene*            m_scene = nullptr;
        PostProcessSettings     m_post_process;
        f64                     m_seconds = 0.0;
        platform::TimePoint     m_work_start;
        f64                     m_work_seconds = 0.0; ///< Without waiting for the display, since the last report.
        u32                     m_frame        = 0;
        bool                    m_is_outdated  = false;
    };

    Status
    run_application(Allocator& allocator, MemoryDomainId window_domain, MemoryDomainId device_domain, u32 max_frames) {
        Array<u64> storage(allocator);
        const auto shaders = read_shaders(storage);
        WG_TRY(shaders.status());

        di::ServiceRegistry registry(allocator);
        WG_TRY(registry.initialize({}));
        registry.bind<Allocator>().to_instance(allocator);
        platform::register_window_system(registry, {.memory_domain = window_domain});
        rhi_vulkan::register_services(registry, {.memory_domain = device_domain});
        render::register_services(registry, {.shaders = shaders.value()});
        registry.require<platform::WindowSystem>();
        registry.require<rhi::Device>();
        registry.require<RenderSystem>();

        di::ServiceContainer container(allocator);
        WG_TRY(container.construct(registry));
        di::ServiceLifecycle lifecycle(allocator);
        WG_TRY(lifecycle.initialize(registry, container));

        RenderSample sample(allocator, container);
        Status       status = sample.initialize();
        if (status) {
            status = sample.run(max_frames);
        }

        sample.shutdown();
        return status;
    }

} // namespace

/** Draws objects that move, disappear and return. An optional number ends the sample after as many frames. */
int main(int argument_count, char** arguments) {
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

    const u32    max_frames = argument_count > 1 ? static_cast<u32>(std::strtoul(arguments[1], nullptr, 10)) : 0;
    const Status status     = run_application(allocator, window_domain.value(), device_domain.value(), max_frames);
    if (!status) {
        WG_LOG_ERROR(LOG_SAMPLE, "The sample failed: {}", to_string(status.get_code()));
    }

    log::shutdown();
    return status ? 0 : 1;
}
