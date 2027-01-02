// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "content.hpp"

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/asset/package_source.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/fsr/fsr_upscaler.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/platform/crash_handler.hpp>
#include <wmoge/platform/platform_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/platform/window_system.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/driver_cache.hpp>
#include <wmoge/render/pipeline_warmup.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/schema/schema_services.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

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

    /** @brief Command line. */
    struct Options {
        std::string project; ///< Folder whose assets are cooked.
        std::string package; ///< Folder with a package, which is used instead.
        u32         max_frames = 0;
    };

    constexpr u32        GRID_SIZE         = 48; ///< Objects along one side of the field.
    constexpr StringView DRIVER_CACHE_PATH = "cache:/driver.wgcache";

    /** @brief Read the shaders that the build target wmoge_shaders places beside the executable. */
    Result<Span<const byte>> read_shaders(StringView path, Array<u64>& storage) noexcept {
        char       buffer[1024];
        const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
        WG_TRY(folder.status());

        io::FileSystem files;
        WG_TRY(files.initialize({.max_files = 1}));
        WG_TRY(files.add_root({.name = "bin", .folder = folder.value()}));
        const auto file = files.open(path);
        if (!file) {
            WG_LOG_ERROR(LOG_SAMPLE, "'{}' is missing. Build the target wmoge_shaders first", path);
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

    /** @brief Imported pillars around the center. They gain and lose detail with the distance to the camera. */
    class Pillars {
    public:
        explicit Pillars(asset::AssetSystem& assets) noexcept
            : m_assets(assets),
              m_group(assets) {}

        Status request() noexcept {
            // The textures follow from the materials.
            WG_TRY(m_group.add("pillar"_sid));
            for (const StringId name : MATERIALS) {
                WG_TRY(m_group.add(name));
            }

            WG_TRY(m_group.add("damage"_sid));
            WG_TRY(m_group.add("distortion"_sid));
            return m_group.request();
        }

        /** @brief Show the screen effects one after another. */
        Status add_screen_effects(FramePacket& packet, f64 seconds) const noexcept {
            if (!m_is_placed) {
                return packet.set_screen_effects({});
            }

            const auto               wave      = static_cast<f32>(std::sin(seconds * 0.5));
            const ActiveScreenEffect effects[] = {
                {.effect = find<ScreenEffect>("distortion"_sid), .strength = wave > 0.0f ? 1.0f : 0.0f},
                {.effect = find<ScreenEffect>("damage"_sid), .strength = std::max(-wave, 0.0f)},
            };
            return packet.set_screen_effects(effects);
        }

        /** @brief Place the pillars once everything is loaded. */
        Status update(PacketWriter& writer) noexcept {
            if (m_is_placed || m_group.get_state() == asset::AssetState::Loading) {
                return StatusCode::Ok;
            }

            WG_TRY(m_group.get_failure());
            for (usize i = 0; i < std::size(MATERIALS); ++i) {
                const auto material = find<MaterialInstance>(MATERIALS[i]);
                const auto pillar   = writer.add_instance({
                    .mesh      = find<Mesh>("pillar"_sid),
                    .materials = {&material, 1},
                    .transform =
                        math::to_affine({.translation = {i % 2 == 0 ? -4.0f : 4.0f, -0.5f, i / 2 == 0 ? -4.0f : 4.0f}}),
                });
                WG_TRY(pillar.status());
            }

            m_is_placed = true;
            return StatusCode::Ok;
        }

        void report() const noexcept {
            if (m_is_placed) {
                WG_LOG_INFO(
                    LOG_SAMPLE,
                    "Loaded levels: pillar {} of {}, bricks {} of {}",
                    m_assets.get_loaded_level(m_assets.find("pillar"_sid)),
                    m_assets.get_level_count(m_assets.find("pillar"_sid)),
                    m_assets.get_loaded_level(m_assets.find("bricks_color"_sid)),
                    m_assets.get_level_count(m_assets.find("bricks_color"_sid))
                );
            }
        }

    private:
        static constexpr StringId MATERIALS[] = {
            "bricks"_sid,
            "bricks_blue"_sid,
            "bricks_glowing"_sid,
            "bricks_flat"_sid,
        };

        template<typename T>
        [[nodiscard]] Handle<T> find(StringId name) const noexcept {
            return m_assets.get_handle<T>(m_assets.find(name));
        }

    private:
        asset::AssetSystem& m_assets;
        asset::AssetGroup   m_group;
        bool                m_is_placed = false;
    };

    /** @brief Shows the field in one window. */
    class RenderSample {
    public:
        RenderSample(Allocator& allocator, const di::ServiceContainer& services, asset::AssetSystem* assets) noexcept
            : m_allocator(allocator),
              m_window_system(services.get<platform::WindowSystem>()),
              m_device(services.get<rhi::Device>()),
              m_uploader(services.get<rhi::Uploader>()),
              m_system(services.get<RenderSystem>()),
              m_assets(assets),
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
            m_scene_handle = scene.value();
            m_scene        = &m_system.get_scene(m_scene_handle);
            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(0.4f, -1.0f, -0.6f)), .intensity = 110'000.0f}
            );
            m_scene->get_write_packet().set_environment({
                .sky    = {.mode = render::SkyMode::Atmosphere},
                .clouds = {.coverage = 0.4f},
                .wind   = {.speed = 10.0f},
            });
            WG_TRY(m_field.initialize(m_system, m_allocator));
            return StatusCode::Ok;
        }

        /** @brief Create all pipelines of a packaged game before it starts. Return false if the user leaves. */
        Result<bool> warm_up() noexcept {
            [[maybe_unused]] const platform::TimePoint start = platform::Clock::now();
            PipelineWarmup                             warmup(*m_assets);
            for (u32 finished = 0; !warmup.is_done(); finished = warmup.get_finished_count()) {
                for (const platform::Event& event : m_window_system.pump_events()) {
                    if (event.type == platform::EventType::WindowCloseRequested) {
                        return false;
                    }

                    m_is_outdated = m_is_outdated || event.type == platform::EventType::WindowFramebufferResized;
                }

                m_assets->update();
                warmup.update();
                m_scene->swap_packets();
                WG_TRY(run_frame());
                if (finished != warmup.get_finished_count()) {
                    WG_LOG_INFO(
                        LOG_SAMPLE,
                        "Created the pipelines of {} of {} assets after {} ms",
                        warmup.get_finished_count(),
                        warmup.get_total_count(),
                        platform::to_seconds(platform::Clock::now() - start) * 1000.0
                    );
                }
            }

            return true;
        }

        /** @brief Return the first failure, or Ok when the user leaves or after the number of frames. */
        Status run(u32 max_frames) noexcept {
            if (m_assets != nullptr) {
                WG_TRY(m_pillars.emplace(*m_assets).request());
            }

            const platform::TimePoint start       = platform::Clock::now();
            platform::TimePoint       last_report = start;
            [[maybe_unused]] u32      last_frame  = 0;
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
                m_work_start         = now;
                PacketWriter& writer = m_scene->get_write_packet().get_writer();
                WG_TRY(m_field.update(writer, m_seconds, m_frame));
                if (m_pillars) {
                    m_assets->update();
                    m_system.apply_streaming(*m_assets);
                    m_system.update_streaming({m_scene_handle, get_camera(), get_target().height});
                    WG_TRY(m_pillars->update(writer));
                    WG_TRY(m_pillars->add_screen_effects(m_scene->get_write_packet(), m_seconds));
                }

                m_scene->swap_packets();
                WG_TRY(run_frame());

                const f64 elapsed = platform::to_seconds(now - last_report);
                if (elapsed >= 2.0) {
                    [[maybe_unused]] const SceneStats stats = m_scene->get_stats();
                    WG_LOG_INFO(
                        LOG_SAMPLE,
                        "{} ms per frame, {} of them on the CPU, {} objects in {} draw groups, {} bytes uploaded",
                        elapsed * 1000.0 / (m_frame - last_frame),
                        m_work_seconds * 1000.0 / (m_frame - last_frame),
                        stats.instance_count,
                        stats.draw_group_count,
                        stats.uploaded_bytes
                    );
                    if (m_pillars) {
                        m_pillars->report();
                    }

                    last_report    = now;
                    last_frame     = m_frame;
                    m_work_seconds = 0.0;
                }

                log::flush();
            }

            return StatusCode::Ok;
        }

        void shutdown() noexcept {
            // Meshes of assets can only go after the scene that draws them.
            if (m_scene_handle) {
                m_system.destroy_scene(m_scene_handle);
            }

            m_pillars.reset();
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

        /** @brief Hand finished uploads over to the draws that follow. */
        Status publish_uploads() noexcept {
            rhi::CommandBuffer* const commands = &m_device.acquire_command_buffer(rhi::QueueType::Graphics, 0);
            m_uploader.publish(*commands);
            commands->close();
            return m_device.submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}).status();
        }

        Status render(rhi::TextureHandle image) noexcept {
            WG_TRY(publish_uploads());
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
                               .graph          = m_graph,
                               .scene          = *m_scene,
                               .target         = target,
                               .camera         = get_camera(),
                               .time           = {.seconds = m_seconds},
                               .post_process   = m_post_process,
                               .screen_effects = m_scene->get_read_packet().get_screen_effects(),
                           }));
            }

            WG_TRY(m_graph.compile());
            m_graph.record_all(0);
            WG_TRY(m_uploader.flush(0));
            m_work_seconds += platform::to_seconds(platform::Clock::now() - m_work_start);
            if (!image) {
                return m_graph.submit().status();
            }

            WG_TRY(m_graph.submit({.swapchains = {&m_swapchain, 1}}).status());
            return m_device.present({&m_swapchain, 1});
        }

        /** @brief Circle slowly around the field and come closer from time to time. */
        [[nodiscard]] Camera get_camera() const noexcept {
            const Quat turn     = math::from_axis_angle({0.0f, 1.0f, 0.0f}, static_cast<f32>(m_seconds) * 0.1f);
            const Quat tilt     = math::from_axis_angle({1.0f, 0.0f, 0.0f}, -0.4f);
            const f32  distance = 21.0f + 9.0f * std::cos(static_cast<f32>(m_seconds) * 0.4f);
            return {
                .world_from_camera =
                    {math::to_mat3(turn * tilt), math::rotate(turn, Vec3(0.0f, distance * 0.45f, distance))},
                .vertical_fov = 1.0f,
            };
        }

    private:
        Allocator&              m_allocator;
        platform::WindowSystem& m_window_system;
        rhi::Device&            m_device;
        rhi::Uploader&          m_uploader;
        RenderSystem&           m_system;
        asset::AssetSystem*     m_assets; ///< Null without content.
        rdg::RenderGraph        m_graph;
        Field                   m_field;
        Optional<Pillars>       m_pillars;
        platform::WindowHandle  m_window;
        rhi::SwapchainHandle    m_swapchain;
        RendererHandle          m_renderer;
        SceneHandle             m_scene_handle;
        RenderScene*            m_scene = nullptr;
        PostProcessSettings     m_post_process;
        f64                     m_seconds = 0.0;
        platform::TimePoint     m_work_start;
        f64                     m_work_seconds = 0.0; ///< Without waiting for the display, since the last report.
        u32                     m_frame        = 0;
        bool                    m_is_outdated  = false;
    };

    /** @brief Open the wanted content. The source stays empty without an option. */
    Status
    open_content(const Options& options, io::FileSystem& files, std::unique_ptr<asset::AssetSource>& out_source) {
        WG_TRY(files.initialize({.max_files = 64}));
        if (!options.package.empty()) {
            WG_TRY(files.add_root({.name = "package", .folder = options.package}));
            auto source = std::make_unique<asset::PackageSource>(files);
            WG_TRY(source->open("package:/game.wgmanifest"));
            out_source = std::move(source);
            return StatusCode::Ok;
        }

        if (options.project.empty()) {
            return StatusCode::Ok;
        }

#ifdef WG_SAMPLE_COOKS_CONTENT
        WG_TRY(files.add_root({.name = "project", .folder = options.project, .access = io::RootAccess::ReadWrite}));
        char       buffer[1024];
        const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
        WG_TRY(folder.status());
        WG_TRY(files.add_root({.name = "engine", .folder = folder.value()}));
        return sample::cook_content(files, out_source);
#else
        WG_LOG_ERROR(LOG_SAMPLE, "This build has no tools. Use --package");
        return StatusCode::Unsupported;
#endif
    }

    /** @brief Keep the cache of the driver between two starts. */
    Status add_cache_folder(io::FileSystem& files) {
        char       buffer[1024];
        const auto folder = platform::get_known_path(platform::KnownFolder::UserCache, buffer);
        WG_TRY(folder.status());
        const std::string path = std::string(folder.value()) + "/wmoge_sample_render";
        return files.add_root(
            {.name = "cache", .folder = path, .access = io::RootAccess::ReadWrite, .create_if_missing = true}
        );
    }

    void save_driver_cache(DriverCache& cache, io::FileSystem& files, rhi::Device& device, const Fingerprint* game) {
        if (const Status status = cache.save(files, DRIVER_CACHE_PATH, device, game); !status) {
            WG_LOG_WARNING(LOG_SAMPLE, "The next start compiles all pipelines again: {}", status);
        }
    }

    Status run_application(
        Allocator&     allocator,
        MemoryDomainId window_domain,
        MemoryDomainId device_domain,
        const Options& options
    ) {
        Array<u64> storage(allocator);
        const auto shaders = read_shaders("bin:/shaders/engine.wgshaders", storage);
        WG_TRY(shaders.status());
        Array<u64> fsr_storage(allocator);
        const auto fsr_shaders = read_shaders("bin:/shaders/fsr.wgshaders", fsr_storage);
        WG_TRY(fsr_shaders.status());

        io::FileSystem                      files;
        std::unique_ptr<asset::AssetSource> source;
        WG_TRY(open_content(options, files, source));
        WG_TRY(add_cache_folder(files));
        DriverCache driver_cache(allocator);
        driver_cache.load(files, DRIVER_CACHE_PATH);
        const schema::Type*  type_storage[128] = {};
        schema::TypeRegistry types(type_storage);
        WG_TRY(schema::register_render(types));
        io::AsyncIo async_io(files);
        WG_TRY(async_io.initialize({}));

        di::ServiceRegistry registry(allocator);
        WG_TRY(registry.initialize({}));
        registry.bind<Allocator>().to_instance(allocator);
        platform::register_window_system(registry, {.memory_domain = window_domain});
        rhi_vulkan::register_services(
            registry,
            {
                .memory_domain   = device_domain,
                .frame_data_size = render::get_frame_data_size({}),
                .pipeline_cache  = driver_cache.get_data(),
            }
        );
        rhi::register_uploader(registry, {});
        const RenderSystemDesc system_desc{.shaders = shaders.value()};
        render::register_services(registry, system_desc);
        registry.require<platform::WindowSystem>();
        registry.require<rhi::Device>();
        registry.require<rhi::Uploader>();
        registry.require<RenderSystem>();
        if (source != nullptr) {
            registry.bind<io::FileSystem>().to_instance(files);
            registry.bind<io::AsyncIo>().to_instance(async_io);
            registry.bind<schema::TypeRegistry>().to_instance(types);
            jobs::register_services(registry, {});
            asset::register_services(registry, {.source = source.get()});
            registry.require<asset::LoaderRegistry>();
            registry.require<asset::AssetSystem>();
        }

        di::ServiceContainer container(allocator);
        WG_TRY(container.construct(registry));
        di::ServiceLifecycle lifecycle(allocator);
        WG_TRY(lifecycle.initialize(registry, container));
        container.get<RenderSystem>().set_upscaler(fsr::get_upscaler_type(fsr_shaders.value()));
        if (source != nullptr) {
            WG_TRY(container.get<RenderSystem>().add_loaders(container.get<asset::LoaderRegistry>()));
        }

        asset::AssetSystem* const assets = source != nullptr ? &container.get<asset::AssetSystem>() : nullptr;
        RenderSample              sample(allocator, container, assets);
        Status                    status = sample.initialize();

        // Only a package is a complete list of everything that the game can show.
        auto& device     = container.get<rhi::Device>();
        bool  is_running = true;
        if (status && !options.package.empty()) {
            const Fingerprint game = get_pipeline_key(*source, system_desc);
            if (!driver_cache.is_complete(device, game)) {
                const auto result = sample.warm_up();
                status            = result.status();
                is_running        = status && result.value();
                if (is_running) {
                    save_driver_cache(driver_cache, files, device, &game);
                }
            }
        }

        if (status && is_running) {
            status = sample.run(options.max_frames);
            if (status && options.package.empty()) {
                save_driver_cache(driver_cache, files, device, nullptr);
            }
        }

        sample.shutdown();
        if (assets != nullptr) {
            assets->shutdown();
        }

        return status;
    }

} // namespace

/**
 * Draws objects that move, disappear and return.
 *
 * `--project FOLDER` adds imported models, whose assets are cooked first. `--package FOLDER` takes them from a package.
 * `--frames COUNT` ends the sample after as many frames.
 */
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

    Options options;
    for (int i = 1; i + 1 < argument_count; i += 2) {
        const std::string option = arguments[i];
        if (option == "--frames") {
            options.max_frames = static_cast<u32>(std::strtoul(arguments[i + 1], nullptr, 10));
        } else if (option == "--project") {
            options.project = std::filesystem::absolute(arguments[i + 1]).string();
        } else if (option == "--package") {
            options.package = std::filesystem::absolute(arguments[i + 1]).string();
        }
    }

    const Status status = run_application(allocator, window_domain.value(), device_domain.value(), options);
    if (!status) {
        WG_LOG_ERROR(LOG_SAMPLE, "The sample failed: {}", to_string(status.get_code()));
    }

    log::shutdown();
    return status ? 0 : 1;
}
