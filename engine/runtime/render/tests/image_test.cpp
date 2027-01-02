// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>

namespace wmoge::render::test {

    namespace {

        constexpr rhi::Format FORMAT = rhi::Format::Rgba8Unorm;

        [[nodiscard]] MemoryDomainId get_domain() {
            static const MemoryDomainId domain = memory::register_domain({.name = "render tests"}).value();
            return domain;
        }

    } // namespace

    void CountingSink::write(const LogMessage& message) noexcept {
        if (message.level != LogLevel::Info) {
            ++count;
            std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
        }
    }

    void Image::save(const char* name) const {
        if (!std::filesystem::is_directory("test_images")) {
            return;
        }

        std::ofstream file(std::filesystem::path("test_images") / (std::string(name) + ".ppm"), std::ios::binary);
        file << "P6\n" << width << " " << height << "\n255\n";
        for (const Pixel& pixel : pixels) {
            const char bytes[] = {static_cast<char>(pixel.r), static_cast<char>(pixel.g), static_cast<char>(pixel.b)};
            file.write(bytes, sizeof(bytes));
        }
    }

    i32 get_brightness(const Image::Pixel& pixel) {
        return pixel.r + pixel.g + pixel.b;
    }

    f64 get_difference(const Image& lhs, const Image& rhs) {
        f64 sum = 0.0;
        for (usize i = 0; i < lhs.pixels.size(); ++i) {
            const Image::Pixel& a = lhs.pixels[i];
            const Image::Pixel& b = rhs.pixels[i];
            sum += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
        }

        return sum / static_cast<f64>(lhs.pixels.size() * 3);
    }

    f64 get_squared_difference(const Image& lhs, const Image& rhs) {
        f64 sum = 0.0;
        for (usize i = 0; i < lhs.pixels.size(); ++i) {
            const f64 difference = get_brightness(lhs.pixels[i]) - get_brightness(rhs.pixels[i]);
            sum += difference * difference;
        }

        return sum / static_cast<f64>(lhs.pixels.size());
    }

    i32 get_largest_difference(const Image& lhs, const Image& rhs) {
        i32 largest = 0;
        for (usize i = 0; i < lhs.pixels.size(); ++i) {
            const Image::Pixel& a = lhs.pixels[i];
            const Image::Pixel& b = rhs.pixels[i];
            largest               = std::max({largest, std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
        }

        return largest;
    }

    f64 get_average(const Image& image) {
        f64 sum = 0.0;
        for (const Image::Pixel& pixel : image.pixels) {
            sum += get_brightness(pixel);
        }

        return sum / static_cast<f64>(image.pixels.size() * 3);
    }

    void ImageTest::SetUp() {
        m_live_settings.anti_aliasing             = AntiAliasing::None;
        m_post_process.ambient_occlusion.strength = 0.0f;
        m_post_process.bloom.strength             = 0.0f;
        m_post_process.sparkles.strength          = 0.0f;
        m_post_process.reflections.screen_space   = false;
        m_post_process.exposure.ev                = 0.0f;
        ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
        std::ifstream file(std::filesystem::path(WG_TEST_SHADERS), std::ios::binary);
        if (!file) {
            GTEST_SKIP() << "Build the target wmoge_shaders first";
        }

        const std::string bytes{std::istreambuf_iterator<char>(file), {}};
        m_library.resize(bytes.size() / sizeof(u64) + 1);
        std::memcpy(m_library.data(), bytes.data(), bytes.size());

        ASSERT_TRUE(m_registry.initialize({}));
        rhi_vulkan::register_services(
            m_registry,
            {.memory_domain = get_domain(), .needs_presentation = false, .enables_validation = true}
        );
        rhi::register_uploader(m_registry, {.memory_domain = get_domain(), .staging_size = 16 * 1024 * 1024});
        m_registry.require<rhi::Device>();
        m_registry.require<rhi::Uploader>();
        ASSERT_TRUE(m_container.construct(m_registry));
        const Status status = m_lifecycle.initialize(m_registry, m_container);
        log::flush();
        if (status == StatusCode::Unsupported) {
            m_sink.count = 0;
            GTEST_SKIP() << "No GPU with Vulkan 1.3 and the required features";
        }

        ASSERT_TRUE(status);
        m_device   = &m_container.get<rhi::Device>();
        m_uploader = &m_container.get<rhi::Uploader>();
        m_system   = std::make_unique<RenderSystem>(m_allocator, *m_device, *m_uploader);
        m_graph    = std::make_unique<rdg::RenderGraph>(m_allocator, *m_device);
        ASSERT_TRUE(m_graph->initialize());

        RenderSystemDesc desc           = get_system_desc();
        m_live_settings.texture_quality = desc.settings.texture_quality;
        desc.live_settings              = &m_live_settings;
        desc.shaders                    = std::as_bytes(Span<const u64>(m_library)).first(bytes.size());
        ASSERT_TRUE(m_system->initialize(desc));
        m_scene_handle = m_system->create_scene().value();
        m_scene        = &m_system->get_scene(m_scene_handle);

        create_target(SIZE);
        m_readback = m_device
                         ->create_buffer({
                             .name   = "test readback",
                             .size   = SIZE * SIZE * sizeof(Image::Pixel),
                             .usage  = rhi::BufferUsage::CopyDestination,
                             .memory = rhi::MemoryKind::Readback,
                         })
                         .value();
    }

    void ImageTest::TearDown() {
        if (m_device != nullptr) {
            EXPECT_TRUE(m_device->wait_idle());
            m_graph.reset();
            m_system.reset();
            m_device->destroy(m_target);
            m_device->destroy(m_readback);
        }

        m_lifecycle.shutdown();
        log::flush();
        EXPECT_EQ(m_sink.count, 0u) << "The engine logged warnings or errors";
        log::shutdown();
    }

    RenderSystemDesc ImageTest::get_system_desc() const {
        RenderSystemDesc desc;
        desc.settings.max_instances      = 4096;
        desc.settings.max_visible_draws  = 4096;
        desc.settings.geometry_memory_mb = 16;
        desc.settings.packet_memory_mb   = 4;
        return desc;
    }

    void ImageTest::create_target(u32 size) {
        if (m_target) {
            m_device->destroy(m_target);
        }

        m_target        = m_device
                              ->create_texture({
                                  .name   = "test target",
                                  .format = FORMAT,
                                  .extent = {size, size},
                                  .usage  = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySource,
                              })
                              .value();
        m_target_size   = size;
        m_is_new_target = true;
    }

    Handle<Mesh> ImageTest::create_mesh(const Shape& shape) {
        const MeshLodData lod = shape.get_data();
        return m_system
            ->create_mesh({
                .bounds     = shape.get_bounds(),
                .slot_count = static_cast<u32>(shape.submeshes.size()),
                .lods       = {&lod, 1},
            })
            .value();
    }

    Handle<MaterialInstance>
    ImageTest::create_material(const EngineMaterialDesc& desc, const EngineMaterialValues& values) {
        return m_system->create_engine_instance(m_system->create_engine_material(desc).value(), values).value();
    }

    InstanceHandle ImageTest::add(Handle<Mesh> mesh, Handle<MaterialInstance> material, const Affine3& transform) {
        return m_scene->get_write_packet()
            .get_writer()
            .add_instance({.mesh = mesh, .materials = {&material, 1}, .transform = transform})
            .value();
    }

    rhi::CommandBuffer& ImageTest::begin_commands() {
        m_commands = &m_device->acquire_command_buffer(rhi::QueueType::Graphics, 0);
        return *m_commands;
    }

    Status ImageTest::submit_commands() {
        m_commands->close();
        return m_device->submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&m_commands, 1}}).status();
    }

    Image ImageTest::render(RendererHandle renderer) {
        m_scene->swap_packets();
        EXPECT_TRUE(m_device->begin_frame());
        m_uploader->publish(begin_commands());
        EXPECT_TRUE(submit_commands());
        m_graph->begin();
        EXPECT_TRUE(m_system->begin_frame(*m_graph));
        EXPECT_TRUE(m_uploader->flush(0));
        EXPECT_TRUE(m_scene->apply(m_scene->get_read_packet(), *m_graph));
        const rdg::TextureRef target = m_graph->import_texture(
            "target",
            m_target,
            {
                .before = m_is_new_target ? rhi::ResourceState::Undefined : rhi::ResourceState::CopySource,
                .after  = rhi::ResourceState::CopySource,
            }
        );
        const rdg::BufferRef readback = m_graph->import_buffer(
            "readback",
            m_readback,
            {
                .before = m_is_first ? rhi::ResourceState::Undefined : rhi::ResourceState::CopyDestination,
                .after  = rhi::ResourceState::CopyDestination,
            }
        );
        m_is_new_target = false;
        m_is_first      = false;
        EXPECT_TRUE(m_system->get_renderer(renderer).render({
            .graph             = *m_graph,
            .scene             = *m_scene,
            .target            = target,
            .camera            = m_camera,
            .time              = m_time,
            .post_process      = m_post_process,
            .color_table_blend = m_color_table_blend,
            .screen_effects    = m_screen_effects,
            .camera_cut        = std::exchange(m_is_cut, false),
        }));
#if WG_ENABLE_NON_RETAIL
        EXPECT_TRUE(m_system->render_debug_ui({
            .graph  = *m_graph,
            .target = target,
            .size   = {.width = m_target_size, .height = m_target_size, .format = rhi::Format::Rgba8Unorm},
            .quads  = m_debug_quads,
        }));
#endif
        m_graph->add_pass(
            "read back",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(target);
                pass.copy_destination(readback);
            },
            [=](rdg::PassContext& context) {
                context.get_command_buffer().copy_texture_to_buffer(
                    {.buffer = context.get_buffer(readback), .region = {.texture = context.get_texture(target)}}
                );
            }
        );
        EXPECT_TRUE(m_graph->compile());
        m_graph->record_all(0);
        EXPECT_TRUE(m_graph->submit());
        m_device->end_frame();
        EXPECT_TRUE(m_device->wait_idle());
        m_time.seconds += m_time.delta;

        const u32 pixel_count = m_target_size * m_target_size;
        Image     image{
            .width  = m_target_size,
            .height = m_target_size,
            .pixels = std::vector<Image::Pixel>(pixel_count),
        };
        std::memcpy(
            image.pixels.data(),
            m_device->get_mapped_data(m_readback).data(),
            pixel_count * sizeof(Image::Pixel)
        );
        return image;
    }

} // namespace wmoge::render::test
