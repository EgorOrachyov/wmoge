// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "shaders/mesh.generated.hpp"
#include "shaders/multiply.generated.hpp"
#include "shaders/pixel.generated.hpp"
#include "shaders/sample.generated.hpp"
#include "shaders/vertex.generated.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi/uploader.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

namespace wmoge::rhi_vulkan::test {
    namespace {

        using namespace rhi;
        using rhi::CompletionQueue;

        constexpr u32 THREAD_COUNT = 4;
        constexpr u32 TARGET_SIZE  = 16;

        /** @brief Counts warnings and errors, so that every validation message fails its test. */
        class CountingSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                if (message.level != LogLevel::Info) {
                    ++m_count;
                    std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
                }
            }

            [[nodiscard]] u32 take() noexcept { return std::exchange(m_count, 0); }

        private:
            u32 m_count = 0;
        };

        /** @brief Root constants of all test shaders. */
        struct Constants {
            std::array<f32, 4> color{};
            f32                depth         = 0.5f;
            u32                factor        = 0;
            u32                texture_index = 0;
            u32                sampler_index = 0;
        };

        [[nodiscard]] MemoryDomainId get_domain() {
            static const MemoryDomainId domain = memory::register_domain({.name = "vulkan tests"}).value();
            return domain;
        }

        class VulkanDeviceTest : public ::testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(m_completions.initialize({.allocator = m_allocator, .capacity = 16}));
                ASSERT_TRUE(m_registry.initialize({}));
                register_services(
                    m_registry,
                    {
                        .memory_domain        = get_domain(),
                        .needs_presentation   = false,
                        .enables_validation   = true,
                        .recording_slot_count = THREAD_COUNT,
                        .max_command_buffers  = 8,
                        .frame_data_size      = 64 * 1024,
                    }
                );
                register_uploader(m_registry, {.staging_size = 1024 * 1024, .max_uploads = 16});
                m_registry.require<Device>();
                m_registry.require<Uploader>();
                ASSERT_TRUE(m_container.construct(m_registry));
                const Status status = m_lifecycle.initialize(m_registry, m_container);
                log::flush();
                if (status == StatusCode::Unsupported) {
                    static_cast<void>(m_sink.take());
                    GTEST_SKIP() << "No GPU with Vulkan 1.3 and the required features";
                }

                ASSERT_TRUE(status);
                m_device   = &m_container.get<Device>();
                m_uploader = &m_container.get<Uploader>();
            }

            void TearDown() override {
                m_lifecycle.shutdown();
                log::flush();
                EXPECT_EQ(m_sink.take(), 0u) << "The device logged warnings or errors";
                log::shutdown();
            }

            /** @brief Record and submit one frame, then wait for it. */
            template<typename Record>
            SubmitPoint run(Record&& record, QueueType queue = QueueType::Graphics) {
                EXPECT_TRUE(m_device->begin_frame());
                CommandBuffer& commands = m_device->acquire_command_buffer(queue, 0);
                record(commands);
                commands.close();
                const SubmitPoint point = submit(commands);
                m_device->end_frame();
                EXPECT_TRUE(m_device->wait_idle());
                return point;
            }

            SubmitPoint submit(CommandBuffer& commands) {
                CommandBuffer* const list[] = {&commands};
                const auto           point = m_device->submit({.queue = commands.get_queue(), .command_buffers = list});
                EXPECT_TRUE(point);
                return point ? point.value() : SubmitPoint{};
            }

            [[nodiscard]] BufferHandle
            make_buffer(u64 size, Flags<BufferUsage> usage, MemoryKind memory = MemoryKind::GpuOnly) {
                const auto buffer =
                    m_device->create_buffer({.name = "test buffer", .size = size, .usage = usage, .memory = memory});
                EXPECT_TRUE(buffer);
                return buffer ? buffer.value() : BufferHandle{};
            }

            [[nodiscard]] BufferHandle make_readback(u64 size) {
                return make_buffer(size, BufferUsage::CopyDestination, MemoryKind::Readback);
            }

            [[nodiscard]] TextureHandle make_target(Format format, Flags<TextureUsage> usage) {
                const auto texture = m_device->create_texture(
                    {.name = "test target", .format = format, .extent = {TARGET_SIZE, TARGET_SIZE}, .usage = usage}
                );
                EXPECT_TRUE(texture);
                return texture ? texture.value() : TextureHandle{};
            }

            template<usize SIZE>
            [[nodiscard]] ShaderHandle make_shader(
                const unsigned char (&code)[SIZE],
                ShaderStage         stage,
                StringView          entry_point,
                const ShaderLayout& layout
            ) {
                const auto shader = m_device->create_shader({
                    .name        = entry_point,
                    .stage       = stage,
                    .entry_point = entry_point,
                    .code        = std::as_bytes(Span<const unsigned char>(code)),
                    .layout      = layout,
                });
                EXPECT_TRUE(shader);
                return shader ? shader.value() : ShaderHandle{};
            }

            template<usize SIZE>
            [[nodiscard]] ComputePipelineHandle make_compute_pipeline(
                const unsigned char (&code)[SIZE],
                StringView          entry_point,
                const ShaderLayout& layout
            ) {
                const ShaderHandle shader   = make_shader(code, ShaderStage::Compute, entry_point, layout);
                const auto         pipeline = m_device->create_pipeline({.name = entry_point, .shader = shader});
                m_device->destroy(shader);
                EXPECT_TRUE(pipeline);
                return pipeline ? pipeline.value() : ComputePipelineHandle{};
            }

            template<typename T>
            [[nodiscard]] Span<T> map(BufferHandle buffer) {
                const Span<byte> data = m_device->get_mapped_data(buffer);
                return {reinterpret_cast<T*>(data.data()), data.size() / sizeof(T)};
            }

            void draw_triangle(bool uses_mesh_shader);

            SystemAllocator      m_allocator;
            CountingSink         m_sink;
            CompletionQueue      m_completions;
            di::ServiceRegistry  m_registry{m_allocator};
            di::ServiceContainer m_container{m_allocator};
            di::ServiceLifecycle m_lifecycle{m_allocator};
            Device*              m_device   = nullptr;
            Uploader*            m_uploader = nullptr;
        };

        TEST_F(VulkanDeviceTest, CopiesBuffersAndNotifies) {
            const BufferHandle source   = make_buffer(1024, BufferUsage::CopySource | BufferUsage::CopyDestination);
            const BufferHandle readback = make_readback(1024);

            const SubmitPoint point = run([&](CommandBuffer& commands) {
                commands.fill_buffer(source, 0, 512, 0x1234'5678);
                commands.fill_buffer(source, 512, 512, 7);
                commands.barrier(
                    {.buffer = source, .before = ResourceState::CopyDestination, .after = ResourceState::CopySource}
                );
                commands.copy_buffer({.source = source, .source_offset = 256, .destination = readback, .size = 768});
            });
            ASSERT_TRUE(m_device->notify(point, m_completions, 42));
            ASSERT_TRUE(m_device->wait_idle());
            u32 notified = 0;
            m_completions.drain([&](const Completion& completion) {
                ++notified;
                EXPECT_TRUE(completion.status);
                EXPECT_EQ(completion.user_data, 42u);
                EXPECT_EQ(completion.point, point);
            });
            EXPECT_EQ(notified, 1u);

            const Span<u32> data = map<u32>(readback);
            EXPECT_TRUE(std::ranges::all_of(data.first(64), [](u32 value) { return value == 0x1234'5678; }));
            EXPECT_TRUE(std::ranges::all_of(data.subspan(64, 128), [](u32 value) { return value == 7; }));
            m_device->destroy(source);
            m_device->destroy(readback);
        }

        TEST_F(VulkanDeviceTest, UploadsDataThroughTheTransferQueue) {
            constexpr u32       SIZE       = 64;
            constexpr u32       MIP_OFFSET = SIZE * SIZE * 4;
            constexpr u32       TOTAL      = MIP_OFFSET + SIZE * SIZE;
            const TextureHandle texture =
                m_device
                    ->create_texture({
                        .name      = "uploaded texture",
                        .format    = Format::Rgba8Unorm,
                        .extent    = {SIZE, SIZE},
                        .mip_count = 2,
                        .usage     = TextureUsage::Sampled | TextureUsage::CopySource | TextureUsage::CopyDestination,
                    })
                    .value();
            const BufferHandle buffer = make_buffer(TOTAL, BufferUsage::CopySource | BufferUsage::CopyDestination);

            std::vector<byte> expected(TOTAL);
            for (u32 i = 0; i < TOTAL; ++i) {
                expected[i] = static_cast<byte>(i * 31 + i / 251);
            }

            const auto texture_block = m_uploader->reserve(TOTAL);
            const auto buffer_block  = m_uploader->reserve(TOTAL);
            ASSERT_TRUE(texture_block && buffer_block);
            std::ranges::copy(expected, texture_block.value().data.begin());
            std::ranges::copy(expected, buffer_block.value().data.begin());
            const TextureUploadRegion regions[] = {{.offset = 0, .mip = 0}, {.offset = MIP_OFFSET, .mip = 1}};
            ASSERT_TRUE(m_uploader->submit(
                TextureUploadDesc{
                    .block       = texture_block.value().handle,
                    .destination = texture,
                    .regions     = regions,
                    .final_state = ResourceState::CopySource,
                    .queue       = &m_completions,
                }
            ));
            ASSERT_TRUE(m_uploader->submit(
                BufferUploadDesc{
                    .block       = buffer_block.value().handle,
                    .destination = buffer,
                    .size        = TOTAL,
                    .final_state = ResourceState::CopySource,
                    .queue       = &m_completions,
                }
            ));

            u32 completed = 0;
            for (u32 frame = 0; frame < 100 && completed < 2; ++frame) {
                ASSERT_TRUE(m_device->begin_frame());
                CommandBuffer& commands = m_device->acquire_command_buffer(QueueType::Graphics, 0);
                m_uploader->publish(commands);
                commands.close();
                submit(commands);
                ASSERT_TRUE(m_uploader->flush(0));
                m_device->end_frame();
                for (Completion completion; m_completions.poll({&completion, 1}) != 0; ++completed) {
                    EXPECT_TRUE(completion.status);
                }
            }

            ASSERT_EQ(completed, 2u);
            const BufferHandle from_texture = make_readback(TOTAL);
            const BufferHandle from_buffer  = make_readback(TOTAL);
            run([&](CommandBuffer& commands) {
                commands.copy_texture_to_buffer({.buffer = from_texture, .region = {.texture = texture, .mip = 0}});
                commands.copy_texture_to_buffer(
                    {.buffer = from_texture, .buffer_offset = MIP_OFFSET, .region = {.texture = texture, .mip = 1}}
                );
                commands.copy_buffer({.source = buffer, .destination = from_buffer, .size = TOTAL});
            });
            EXPECT_TRUE(std::ranges::equal(m_device->get_mapped_data(from_texture), expected));
            EXPECT_TRUE(std::ranges::equal(m_device->get_mapped_data(from_buffer), expected));
            m_device->destroy(texture);
            m_device->destroy(buffer);
            m_device->destroy(from_texture);
            m_device->destroy(from_buffer);
        }

        TEST_F(VulkanDeviceTest, ComputesOnSeparateQueueFromFrameData) {
            constexpr u32       COUNT      = 64;
            const ShaderBinding bindings[] = {
                {.set = 1, .slot = 0, .type = BindingType::Buffer},
                {.set = 1, .slot = 1, .type = BindingType::WritableBuffer},
            };
            const ComputePipelineHandle pipeline = make_compute_pipeline(
                MULTIPLY_SHADER,
                "multiply_main",
                {.bindings = bindings, .root_constant_size = sizeof(Constants), .group_size = {16, 1, 1}}
            );
            const BufferHandle output   = make_buffer(COUNT * 4, BufferUsage::ShaderWrite | BufferUsage::CopySource);
            const BufferHandle readback = make_readback(COUNT * 4);

            run(
                [&](CommandBuffer& commands) {
                    const auto input = m_device->allocate_frame_data(COUNT * 4);
                    ASSERT_TRUE(input);
                    for (u32 i = 0; i < COUNT; ++i) {
                        std::memcpy(input.value().data.data() + i * sizeof(i), &i, sizeof(i));
                    }

                    commands.bind_pipeline(pipeline);
                    commands.bind_resources(
                        1,
                        std::array{
                            make_buffer_binding(0, input.value().buffer, input.value().offset, COUNT * 4),
                            make_writable_buffer_binding(1, output),
                        }
                    );
                    commands.set_root_constants(Constants{.factor = 3});
                    commands.dispatch(COUNT / 16);
                    commands.barrier(
                        {.buffer        = output,
                         .before        = ResourceState::ShaderWrite,
                         .after         = ResourceState::CopySource,
                         .before_stages = ShaderStage::Compute}
                    );
                    commands.copy_buffer({.source = output, .destination = readback, .size = COUNT * 4});
                },
                QueueType::Compute
            );

            const Span<u32> data = map<u32>(readback);
            for (u32 i = 0; i < COUNT; ++i) {
                EXPECT_EQ(data[i], i * 3);
            }

            m_device->destroy(pipeline);
            m_device->destroy(output);
            m_device->destroy(readback);
        }

        TEST_F(VulkanDeviceTest, SamplesBindlessTextures) {
            const ShaderBinding         bindings[] = {{.set = 2, .slot = 0, .type = BindingType::WritableTexture}};
            const ComputePipelineHandle pipeline   = make_compute_pipeline(
                SAMPLE_SHADER,
                "sample_main",
                {.bindings = bindings, .root_constant_size = sizeof(Constants), .group_size = {4, 4, 1}}
            );
            const TextureHandle source =
                make_target(Format::Rgba8Unorm, TextureUsage::Sampled | TextureUsage::RenderTarget);
            const TextureHandle target =
                make_target(Format::Rgba8Unorm, TextureUsage::Writable | TextureUsage::CopySource);
            const auto sampler = m_device->create_sampler(
                {.name = "nearest", .min_filter = Filter::Nearest, .mag_filter = Filter::Nearest}
            );
            ASSERT_TRUE(sampler);
            const BufferHandle readback = make_readback(2 * 64);

            run([&](CommandBuffer& commands) {
                commands.barrier({.texture = source, .after = ResourceState::RenderTarget});
                const ColorAttachment color{
                    .view        = m_device->get_default_view(source),
                    .load        = LoadOp::Clear,
                    .clear_color = {0.0f, 1.0f, 0.0f, 1.0f},
                };
                commands.begin_rendering({.colors = {&color, 1}});
                commands.end_rendering();
                commands.barrier(
                    {.texture      = source,
                     .before       = ResourceState::RenderTarget,
                     .after        = ResourceState::ShaderRead,
                     .after_stages = ShaderStage::Compute}
                );

                commands.bind_pipeline(pipeline);
                const ResourceBinding binding = make_writable_texture_binding(0, m_device->get_default_view(target));
                commands.bind_resources(2, {&binding, 1});
                Flags<ResourceState> before;
                for (u32 pass = 0; pass < 2; ++pass) {
                    // The second pass reads the fallback texture in slot zero.
                    const TextureIndex texture = pass == 0 ? m_device->get_shader_index(source) : TextureIndex{};
                    commands.barrier(
                        {.texture      = target,
                         .before       = before,
                         .after        = ResourceState::ShaderWrite,
                         .after_stages = ShaderStage::Compute}
                    );
                    commands.set_root_constants(
                        Constants{
                            .texture_index = texture.value,
                            .sampler_index = m_device->get_shader_index(sampler.value()).value,
                        }
                    );
                    commands.dispatch(1);
                    commands.barrier(
                        {.texture       = target,
                         .before        = ResourceState::ShaderWrite,
                         .after         = ResourceState::CopySource,
                         .before_stages = ShaderStage::Compute}
                    );
                    commands.copy_texture_to_buffer(
                        {.buffer        = readback,
                         .buffer_offset = pass * 64,
                         .region        = {.texture = target, .extent = {4, 4}}}
                    );
                    before = ResourceState::CopySource;
                }
            });

            const Span<u32> data = map<u32>(readback);
            EXPECT_TRUE(std::ranges::all_of(data.first(16), [](u32 color) { return color == 0xFF00'FF00; }));
            EXPECT_EQ(std::ranges::count(data.last(16), 0xFFFF'00FF), 8);
            EXPECT_EQ(std::ranges::count(data.last(16), 0xFF00'0000), 8);
            m_device->destroy(sampler.value());
            m_device->destroy(source);
            m_device->destroy(target);
            m_device->destroy(pipeline);
            m_device->destroy(readback);
        }

        void VulkanDeviceTest::draw_triangle(bool uses_mesh_shader) {
            const ShaderHandle geometry =
                uses_mesh_shader
                    ? make_shader(MESH_SHADER, ShaderStage::Mesh, "mesh_main", {.group_size = {1, 1, 1}})
                    : make_shader(VERTEX_SHADER, ShaderStage::Vertex, "vertex_main", {.root_constant_size = 32});
            const ShaderHandle pixel =
                make_shader(PIXEL_SHADER, ShaderStage::Pixel, "pixel_main", {.root_constant_size = 32});
            const ColorTargetDesc color_target{.format = Format::Rgba8Unorm};
            const auto            pipeline = m_device->create_pipeline(
                GraphicsPipelineDesc{
                    .name          = "triangle",
                    .vertex_shader = uses_mesh_shader ? ShaderHandle{} : geometry,
                    .mesh_shader   = uses_mesh_shader ? geometry : ShaderHandle{},
                    .pixel_shader  = pixel,
                    .color_targets = {&color_target, 1},
                    .depth_format  = Format::D32Float,
                    .depth_stencil = {.tests_depth = true, .writes_depth = true},
                }
            );
            ASSERT_TRUE(pipeline);
            m_device->destroy(geometry);
            m_device->destroy(pixel);

            const TextureHandle color =
                make_target(Format::Rgba8Unorm, TextureUsage::RenderTarget | TextureUsage::CopySource);
            const TextureHandle depth =
                make_target(Format::D32Float, TextureUsage::DepthStencil | TextureUsage::CopySource);
            constexpr u32      BYTES    = TARGET_SIZE * TARGET_SIZE * 4;
            const BufferHandle readback = make_readback(2 * BYTES);
            const BufferHandle arguments =
                make_buffer(64, BufferUsage::IndirectArguments | BufferUsage::CopyDestination);

            run([&](CommandBuffer& commands) {
                const CommandRegion region(commands, "draw triangle");

                // One indirect draw of three vertices, or of one mesh shader group, with the draw count behind it.
                commands.fill_buffer(arguments, 0, 64, 0);
                commands.barrier(
                    {.buffer = arguments,
                     .before = ResourceState::CopyDestination,
                     .after  = ResourceState::CopyDestination}
                );
                commands.fill_buffer(arguments, 0, 4, uses_mesh_shader ? 1 : 3);
                commands.fill_buffer(arguments, 4, 4, 1);
                commands.fill_buffer(arguments, 8, 4, uses_mesh_shader ? 1 : 0);
                commands.fill_buffer(arguments, 32, 4, 1);
                commands.barrier(
                    std::array{
                        Barrier{.texture = color, .after = ResourceState::RenderTarget},
                        Barrier{.texture = depth, .after = ResourceState::DepthWrite},
                        Barrier{
                            .buffer = arguments,
                            .before = ResourceState::CopyDestination,
                            .after  = ResourceState::IndirectArguments,
                        },
                    }
                );

                const ColorAttachment color_attachment{
                    .view        = m_device->get_default_view(color),
                    .load        = LoadOp::Clear,
                    .clear_color = {0.0f, 0.0f, 1.0f, 1.0f},
                };
                commands.begin_rendering({
                    .colors = {&color_attachment, 1},
                    .depth  = {.view = m_device->get_default_view(depth), .depth_load = LoadOp::Clear},
                });
                commands.set_viewport({.width = TARGET_SIZE, .height = TARGET_SIZE});
                commands.set_scissor({.width = TARGET_SIZE, .height = TARGET_SIZE});
                commands.bind_pipeline(pipeline.value());
                commands.set_root_constants(Constants{.color = {1.0f, 0.0f, 0.0f, 1.0f}});
                const IndirectDrawDesc draw{
                    .arguments    = arguments,
                    .draw_count   = 1,
                    .count        = arguments,
                    .count_offset = 32,
                };
                if (uses_mesh_shader) {
                    commands.draw_mesh_indirect(draw);
                } else {
                    commands.draw_indirect(draw);
                }

                // Farther than the first triangle, except that the mesh shader ignores the constant.
                if (!uses_mesh_shader) {
                    commands.set_root_constants(Constants{.color = {0.0f, 1.0f, 0.0f, 1.0f}, .depth = 0.25f});
                    commands.draw(3);
                }

                commands.end_rendering();
                commands.barrier(
                    std::array{
                        Barrier{
                            .texture = color,
                            .before  = ResourceState::RenderTarget,
                            .after   = ResourceState::CopySource
                        },
                        Barrier{
                            .texture = depth,
                            .before  = ResourceState::DepthWrite,
                            .after   = ResourceState::CopySource
                        },
                    }
                );
                commands.copy_texture_to_buffer({.buffer = readback, .region = {.texture = color}});
                commands.copy_texture_to_buffer(
                    {.buffer = readback, .buffer_offset = BYTES, .region = {.texture = depth}}
                );
            });

            // The triangle covers the upper left half, so the image also shows the direction of the axes.
            const Span<u32> colors = map<u32>(readback).first(BYTES / 4);
            const Span<f32> depths = map<f32>(readback).last(BYTES / 4);
            for (u32 y = 0; y < TARGET_SIZE; ++y) {
                for (u32 x = 0; x < TARGET_SIZE; ++x) {
                    if (x + y == TARGET_SIZE - 1) {
                        continue; // The edge runs through these pixels.
                    }

                    const bool is_covered = x + y < TARGET_SIZE;
                    EXPECT_EQ(colors[y * TARGET_SIZE + x], is_covered ? 0xFF00'00FF : 0xFFFF'0000);
                    EXPECT_EQ(depths[y * TARGET_SIZE + x], is_covered ? 0.5f : 0.0f);
                }
            }

            m_device->destroy(pipeline.value());
            m_device->destroy(color);
            m_device->destroy(depth);
            m_device->destroy(readback);
            m_device->destroy(arguments);
        }

        TEST_F(VulkanDeviceTest, DrawsOffscreenWithDepthAndIndirectArguments) {
            draw_triangle(false);
        }

        TEST_F(VulkanDeviceTest, DrawsWithMeshShader) {
            if (!m_device->get_caps().has_mesh_shaders) {
                GTEST_SKIP() << "The GPU has no mesh shaders";
            }

            draw_triangle(true);
        }

        TEST_F(VulkanDeviceTest, ReleasesMemoryAfterTheFramesInFlight) {
            const u64           before = m_device->get_memory_stats().used[0];
            const TextureHandle texture =
                make_target(Format::Rgba16Float, TextureUsage::Sampled | TextureUsage::Writable);
            const auto view = m_device->create_view({.name = "test view", .texture = texture});
            ASSERT_TRUE(view);
            EXPECT_NE(m_device->get_shader_index(view.value()), m_device->get_shader_index(texture));
            EXPECT_GT(m_device->get_memory_stats().used[0], before);

            ASSERT_TRUE(m_device->begin_frame());
            m_device->destroy(texture);
            m_device->end_frame();
            ASSERT_TRUE(m_device->begin_frame());
            EXPECT_GT(m_device->get_memory_stats().used[0], before);
            m_device->end_frame();
            ASSERT_TRUE(m_device->begin_frame());
            EXPECT_EQ(m_device->get_memory_stats().used[0], before);
            m_device->end_frame();
        }

        TEST_F(VulkanDeviceTest, RecordsInParallelWithoutAllocations) {
            constexpr u32                          FRAMES = 32;
            std::array<BufferHandle, THREAD_COUNT> buffers;
            std::ranges::generate(buffers, [&] { return make_readback(256); });

            const auto render_frame = [&](u32 frame) {
                ASSERT_TRUE(m_device->begin_frame());
                std::array<CommandBuffer*, THREAD_COUNT> commands{};
                std::array<std::thread, THREAD_COUNT>    threads;
                for (u32 i = 0; i < THREAD_COUNT; ++i) {
                    threads[i] = std::thread([&, i] {
                        CommandBuffer& own = m_device->acquire_command_buffer(QueueType::Graphics, i);
                        for (u32 word = 0; word < 64; ++word) {
                            own.fill_buffer(buffers[i], word * 4, 4, frame * 1000 + i);
                        }

                        own.barrier({
                            .buffer = buffers[i],
                            .before = ResourceState::CopyDestination,
                            .after  = ResourceState::CopyDestination,
                        });
                        own.close();
                        commands[i] = &own;
                    });
                }

                std::ranges::for_each(threads, &std::thread::join);
                ASSERT_TRUE(m_device->submit({.command_buffers = commands}));
                m_device->end_frame();
            };

            for (u32 frame = 0; frame < 4; ++frame) {
                render_frame(frame);
            }

            const u64 allocations = memory::get_domain_stats(get_domain()).allocation_count;
            for (u32 frame = 4; frame < FRAMES; ++frame) {
                render_frame(frame);
            }

            EXPECT_EQ(memory::get_domain_stats(get_domain()).allocation_count, allocations);
#if WG_ENABLE_STATS
            const DeviceStats stats = m_device->get_stats();
            EXPECT_EQ(stats.submissions, 1u);
            EXPECT_EQ(stats.command_buffers, THREAD_COUNT);
            EXPECT_EQ(stats.commands.copies, THREAD_COUNT * 64);
            EXPECT_EQ(stats.commands.barriers, THREAD_COUNT);
#endif
            ASSERT_TRUE(m_device->wait_idle());
            for (u32 i = 0; i < THREAD_COUNT; ++i) {
                EXPECT_EQ(map<u32>(buffers[i])[63], (FRAMES - 1) * 1000 + i);
                m_device->destroy(buffers[i]);
            }
        }

    } // namespace
} // namespace wmoge::rhi_vulkan::test
