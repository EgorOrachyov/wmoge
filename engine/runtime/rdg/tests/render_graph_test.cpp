// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::rdg::test {
    namespace {

        using rhi::LoadOp;
        using rhi::ResourceState;
        using rhi::ShaderStage;

        class SilentSink final : public LogSink {
        public:
            void write(const LogMessage&) noexcept override {}
        };

        /** @brief Command as text, or a barrier. */
        struct Command {
            std::string  name;
            rhi::Barrier barrier;
        };

        [[nodiscard]] bool is_equal(const Command& lhs, const Command& rhs) {
            const rhi::Barrier& a = lhs.barrier;
            const rhi::Barrier& b = rhs.barrier;
            return lhs.name == rhs.name && a.texture == b.texture && a.buffer == b.buffer && a.before == b.before
                   && a.after == b.after && a.before_stages == b.before_stages && a.after_stages == b.after_stages
                   && a.discard == b.discard && a.texture_range.base_mip == b.texture_range.base_mip
                   && a.texture_range.mip_count == b.texture_range.mip_count
                   && a.texture_range.base_layer == b.texture_range.base_layer
                   && a.texture_range.layer_count == b.texture_range.layer_count;
        }

        /** @brief Remembers commands and lets the null device check them. */
        class SpyCommandBuffer final : public rhi::CommandBuffer {
        public:
            void reset(rhi::CommandBuffer& target) {
                m_target = &target;
                m_commands.clear();
            }

            [[nodiscard]] rhi::CommandBuffer& get_target() const { return *m_target; }
            [[nodiscard]] const std::vector<Command>& get_commands() const { return m_commands; }

            rhi::QueueType get_queue() const noexcept override { return m_target->get_queue(); }
            void close() noexcept override { m_target->close(); }

            using CommandBuffer::barrier;
            using CommandBuffer::set_root_constants;
            void barrier(Span<const rhi::Barrier> barriers) noexcept override {
                m_target->barrier(barriers);
                m_commands.push_back({"barriers", {}});
                for (const rhi::Barrier& barrier : barriers) {
                    m_commands.push_back({"barrier", barrier});
                }
            }
            void begin_rendering(const rhi::RenderingDesc& desc) noexcept override {
                m_target->begin_rendering(desc);
                m_commands.push_back({"begin", {}});
            }
            void end_rendering() noexcept override {
                m_target->end_rendering();
                m_commands.push_back({"end", {}});
            }
            void bind_pipeline(rhi::GraphicsPipelineHandle pipeline) noexcept override {
                m_target->bind_pipeline(pipeline);
            }
            void bind_pipeline(rhi::ComputePipelineHandle pipeline) noexcept override {
                m_target->bind_pipeline(pipeline);
            }
            void bind_resources(u32 set, Span<const rhi::ResourceBinding> bindings) noexcept override {
                m_target->bind_resources(set, bindings);
            }
            void set_root_constants(Span<const byte> constants) noexcept override {
                m_target->set_root_constants(constants);
            }
            void set_viewport(const rhi::Viewport& viewport) noexcept override {
                m_target->set_viewport(viewport);
                m_commands.push_back({"viewport " + std::to_string(static_cast<int>(viewport.width)), {}});
            }
            void set_scissor(const rhi::ScissorRect& scissor) noexcept override {
                m_target->set_scissor(scissor);
                m_commands.push_back({"scissor " + std::to_string(scissor.width), {}});
            }
            void bind_index_buffer(rhi::BufferHandle buffer, u64 offset, rhi::IndexFormat format) noexcept override {
                m_target->bind_index_buffer(buffer, offset, format);
            }
            void draw(u32 vertices, u32 instances, u32 first_vertex, u32 first_instance) noexcept override {
                m_target->draw(vertices, instances, first_vertex, first_instance);
            }
            void draw_indexed(u32 a, u32 b, u32 c, i32 d, u32 e) noexcept override {
                m_target->draw_indexed(a, b, c, d, e);
            }
            void draw_indirect(const rhi::IndirectDrawDesc& desc) noexcept override { m_target->draw_indirect(desc); }
            void draw_indexed_indirect(const rhi::IndirectDrawDesc& desc) noexcept override {
                m_target->draw_indexed_indirect(desc);
            }
            void draw_mesh(u32 x, u32 y, u32 z) noexcept override { m_target->draw_mesh(x, y, z); }
            void draw_mesh_indirect(const rhi::IndirectDrawDesc& desc) noexcept override {
                m_target->draw_mesh_indirect(desc);
            }
            void dispatch(u32 x, u32 y, u32 z) noexcept override { m_target->dispatch(x, y, z); }
            void dispatch_indirect(rhi::BufferHandle arguments, u64 offset) noexcept override {
                m_target->dispatch_indirect(arguments, offset);
            }
            void copy_buffer(const rhi::BufferCopy& copy) noexcept override { m_target->copy_buffer(copy); }
            void copy_buffer_to_texture(const rhi::BufferTextureCopy& copy) noexcept override {
                m_target->copy_buffer_to_texture(copy);
            }
            void copy_texture_to_buffer(const rhi::BufferTextureCopy& copy) noexcept override {
                m_target->copy_texture_to_buffer(copy);
            }
            void copy_texture(const rhi::TextureCopy& copy) noexcept override { m_target->copy_texture(copy); }
            void fill_buffer(rhi::BufferHandle buffer, u64 offset, u64 size, u32 value) noexcept override {
                m_target->fill_buffer(buffer, offset, size, value);
            }
            /** @brief Tests mark their passes with regions, independently of profiling. */
            void begin_region(StringView name) noexcept override {
                m_target->begin_region(name);
                if (name.starts_with('#')) {
                    m_commands.push_back({std::string(name), {}});
                }
            }
            void end_region() noexcept override { m_target->end_region(); }

        private:
            rhi::CommandBuffer*  m_target = nullptr;
            std::vector<Command> m_commands;
        };

        /** @brief Forwards to the null device, counts new resources and exposes the submitted commands. */
        class SpyDevice final : public rhi::Device {
        public:
            explicit SpyDevice(rhi::Device& target)
                : m_target(target) {}

            std::vector<Command> submitted;
            u32                  created_count = 0;

            const rhi::DeviceCaps& get_caps() const noexcept override { return m_target.get_caps(); }
            bool supports_format(rhi::Format format, Flags<rhi::TextureUsage> usage) const noexcept override {
                return m_target.supports_format(format, usage);
            }
            bool is_lost() const noexcept override { return m_target.is_lost(); }
            rhi::MemoryStats get_memory_stats() const noexcept override { return m_target.get_memory_stats(); }
            Span<const rhi::RegionTime> get_region_times() const noexcept override { return {}; }
            rhi::DeviceStats get_stats() const noexcept override { return m_target.get_stats(); }
            Result<rhi::BufferHandle> create_buffer(const rhi::BufferDesc& desc) noexcept override {
                ++created_count;
                return m_target.create_buffer(desc);
            }
            Result<rhi::TextureHandle> create_texture(const rhi::TextureDesc& desc) noexcept override {
                ++created_count;
                return m_target.create_texture(desc);
            }
            Result<rhi::TextureViewHandle> create_view(const rhi::TextureViewDesc& desc) noexcept override {
                ++created_count;
                return m_target.create_view(desc);
            }
            Result<rhi::SamplerHandle> create_sampler(const rhi::SamplerDesc& desc) noexcept override {
                return m_target.create_sampler(desc);
            }
            Result<rhi::ShaderHandle> create_shader(const rhi::ShaderDesc& desc) noexcept override {
                return m_target.create_shader(desc);
            }
            Result<rhi::GraphicsPipelineHandle>
            create_pipeline(const rhi::GraphicsPipelineDesc& desc) noexcept override {
                return m_target.create_pipeline(desc);
            }
            Result<rhi::ComputePipelineHandle> create_pipeline(const rhi::ComputePipelineDesc& desc) noexcept override {
                return m_target.create_pipeline(desc);
            }
            void destroy(rhi::BufferHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::TextureHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::TextureViewHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::SamplerHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::ShaderHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::GraphicsPipelineHandle handle) noexcept override { m_target.destroy(handle); }
            void destroy(rhi::ComputePipelineHandle handle) noexcept override { m_target.destroy(handle); }
            rhi::TextureDesc get_desc(rhi::TextureHandle texture) const noexcept override {
                return m_target.get_desc(texture);
            }
            rhi::TextureViewHandle get_default_view(rhi::TextureHandle texture) const noexcept override {
                return m_target.get_default_view(texture);
            }
            using Device::get_shader_index;
            rhi::TextureIndex get_shader_index(rhi::TextureViewHandle view) const noexcept override {
                return m_target.get_shader_index(view);
            }
            rhi::SamplerIndex get_shader_index(rhi::SamplerHandle sampler) const noexcept override {
                return m_target.get_shader_index(sampler);
            }
            Span<byte> get_mapped_data(rhi::BufferHandle buffer) const noexcept override {
                return m_target.get_mapped_data(buffer);
            }
            Result<usize> read_pipeline_cache(Span<byte> buffer) noexcept override {
                return m_target.read_pipeline_cache(buffer);
            }
            Status begin_frame() noexcept override {
                m_used = {};
                submitted.clear();
                return m_target.begin_frame();
            }
            void end_frame() noexcept override { m_target.end_frame(); }
            Status wait_idle() noexcept override { return m_target.wait_idle(); }
            Result<rhi::FrameData> allocate_frame_data(u64 size, u64 alignment) noexcept override {
                return m_target.allocate_frame_data(size, alignment);
            }
            rhi::CommandBuffer& acquire_command_buffer(rhi::QueueType queue, u32 slot) noexcept override {
                SpyCommandBuffer& spy = m_command_buffers[slot][m_used[slot]++];
                spy.reset(m_target.acquire_command_buffer(queue, slot));
                return spy;
            }
            void discard(rhi::CommandBuffer& command_buffer) noexcept override {
                m_target.discard(static_cast<SpyCommandBuffer&>(command_buffer).get_target());
            }
            Result<rhi::SubmitPoint> submit(const rhi::SubmitDesc& desc) noexcept override {
                rhi::CommandBuffer* targets[8] = {};
                usize               count      = 0;
                for (rhi::CommandBuffer* command_buffer : desc.command_buffers) {
                    const auto& spy  = static_cast<const SpyCommandBuffer&>(*command_buffer);
                    targets[count++] = &spy.get_target();
                    submitted.insert(submitted.end(), spy.get_commands().begin(), spy.get_commands().end());
                }

                rhi::SubmitDesc forwarded = desc;
                forwarded.command_buffers = Span<rhi::CommandBuffer* const>(targets, count);
                return m_target.submit(forwarded);
            }
            bool is_complete(rhi::SubmitPoint point) const noexcept override { return m_target.is_complete(point); }
            Status notify(rhi::SubmitPoint point, rhi::CompletionQueue& queue, u64 data) noexcept override {
                return m_target.notify(point, queue, data);
            }
            Result<rhi::SwapchainHandle> create_swapchain(const rhi::SwapchainDesc& desc) noexcept override {
                return m_target.create_swapchain(desc);
            }
            void destroy(rhi::SwapchainHandle swapchain) noexcept override { m_target.destroy(swapchain); }
            Status resize(rhi::SwapchainHandle swapchain, u32 width, u32 height) noexcept override {
                return m_target.resize(swapchain, width, height);
            }
            rhi::SwapchainInfo get_swapchain_info(rhi::SwapchainHandle swapchain) const noexcept override {
                return m_target.get_swapchain_info(swapchain);
            }
            Result<rhi::SwapchainImage> acquire(rhi::SwapchainHandle swapchain) noexcept override {
                return m_target.acquire(swapchain);
            }
            Status present(Span<const rhi::SwapchainHandle> swapchains) noexcept override {
                return m_target.present(swapchains);
            }

        private:
            rhi::Device&                                   m_target;
            std::array<std::array<SpyCommandBuffer, 4>, 4> m_command_buffers;
            std::array<u32, 4>                             m_used{};
        };

        constexpr TextureDesc COLOR{.format = rhi::Format::Rgba8Unorm, .extent = {64, 32}};
        constexpr TextureDesc MIPS{.format = rhi::Format::Rgba8Unorm, .extent = {64, 64}, .mip_count = 4};
        constexpr TextureDesc DEPTH{.format = rhi::Format::D32Float, .extent = {64, 32}};
        constexpr BufferDesc  DATA{.size = 1024};
        constexpr auto        COMPUTE = ShaderStage::Compute;
        constexpr auto        PIXEL   = ShaderStage::Pixel;

        class RenderGraphTest : public ::testing::Test {
        protected:
            void SetUp() override { initialize(0, 64); }

            void initialize(u64 lost_submission, u32 max_textures) {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(m_registry.initialize({}));
                rhi::NullDeviceDesc desc;
                desc.device.recording_slot_count = 4;
                desc.device.max_command_buffers  = 4;
                desc.device.frame_data_size      = 4096;
                desc.device.limits               = {64, max_textures, 256, 256, 8, 8, 8, 8, 1};
                desc.lost_submission             = lost_submission;
                rhi::register_null_device(m_registry, desc);
                m_registry.require<rhi::Device>();
                ASSERT_TRUE(m_container.construct(m_registry));
                ASSERT_TRUE(m_lifecycle.initialize(m_registry, m_container));
                m_device = std::make_unique<SpyDevice>(m_container.get<rhi::Device>());
                m_graph  = std::make_unique<RenderGraph>(m_allocator, *m_device);
                ASSERT_TRUE(m_graph->initialize());
            }

            void TearDown() override {
                m_graph.reset();
                m_device.reset();
                m_lifecycle.shutdown();
                log::shutdown();
            }

            /** @brief Run one frame and return the first failure. */
            template<typename Build>
            Status run(Build&& build) {
                static_cast<void>(m_device->begin_frame());
                m_graph->begin();
                build();
                Status status = m_graph->compile();
                if (status) {
                    m_graph->record_all(0);
                    status = m_graph->submit().status();
                }

                m_device->end_frame();
                return status;
            }

            /** @brief Add a pass that marks its position in the submitted commands. */
            template<typename Setup>
            void add_pass(const char* name, Setup&& setup) {
                // Profiling adds a region with the name of the pass, which must not look like a mark.
                m_graph->add_pass(name + 1, setup, [name](PassContext& context) {
                    context.get_command_buffer().begin_region(name);
                    context.get_command_buffer().end_region();
                });
            }

            [[nodiscard]] rhi::TextureHandle create_texture(Flags<rhi::TextureUsage> usage, u32 mip_count = 1) {
                return m_device
                    ->create_texture(
                        {.format = rhi::Format::Rgba8Unorm, .extent = {64, 64}, .mip_count = mip_count, .usage = usage}
                    )
                    .value();
            }

            /** @brief Barriers directly before the named pass, or before the end of the frame for null. */
            [[nodiscard]] std::vector<rhi::Barrier> get_barriers(const char* pass) const {
                std::vector<rhi::Barrier> barriers;
                for (const Command& command : m_device->submitted) {
                    if (pass != nullptr && command.name == pass) {
                        return barriers;
                    }

                    if (command.name == "barrier") {
                        barriers.push_back(command.barrier);
                    } else if (command.name.starts_with('#')) {
                        barriers.clear();
                    }
                }

                EXPECT_EQ(pass, nullptr) << "The pass did not run";
                return barriers;
            }

            [[nodiscard]] bool has_run(const char* pass) const {
                return std::ranges::any_of(m_device->submitted, [&](const Command& command) {
                    return command.name == pass;
                });
            }

            SystemAllocator              m_allocator;
            SilentSink                   m_sink;
            di::ServiceRegistry          m_registry{m_allocator};
            di::ServiceContainer         m_container{m_allocator};
            di::ServiceLifecycle         m_lifecycle{m_allocator};
            std::unique_ptr<SpyDevice>   m_device;
            std::unique_ptr<RenderGraph> m_graph;
        };

        TEST_F(RenderGraphTest, SharesOneBarrierBetweenSuccessiveReads) {
            ASSERT_TRUE(run([&] {
                const TextureRef color = m_graph->create_texture("color", COLOR);
                add_pass("#write", [&](PassBuilder& pass) { pass.render_target(0, color, LoadOp::Clear); });
                add_pass("#pixel", [&](PassBuilder& pass) {
                    pass.read(color, PIXEL);
                    pass.keep();
                });
                add_pass("#compute", [&](PassBuilder& pass) {
                    pass.read(color, COMPUTE);
                    pass.keep();
                });
                add_pass("#copy", [&](PassBuilder& pass) {
                    pass.copy_source(color);
                    pass.keep();
                });
            }));

            const auto barriers = get_barriers("#pixel");
            ASSERT_EQ(barriers.size(), 1u);
            EXPECT_EQ(barriers[0].before, ResourceState::RenderTarget);
            EXPECT_EQ(barriers[0].after, ResourceState::ShaderRead | ResourceState::CopySource);
            EXPECT_EQ(barriers[0].after_stages, PIXEL | COMPUTE);
            EXPECT_FALSE(barriers[0].discard);
            EXPECT_TRUE(get_barriers("#compute").empty());
            EXPECT_TRUE(get_barriers("#copy").empty());
            EXPECT_EQ(m_graph->get_stats().barrier_count, 2u);
        }

        TEST_F(RenderGraphTest, OrdersWritesAndLeavesIndependentPassesAlone) {
            ASSERT_TRUE(run([&] {
                const BufferRef first  = m_graph->create_buffer("first", DATA);
                const BufferRef second = m_graph->create_buffer("second", DATA);
                for (const auto& [name, buffer] : {std::pair("#a", first), {"#b", second}, {"#c", first}}) {
                    add_pass(name, [&](PassBuilder& pass) {
                        pass.write(buffer, COMPUTE);
                        pass.keep();
                    });
                }
            }));
            EXPECT_TRUE(get_barriers("#a").empty());
            EXPECT_TRUE(get_barriers("#b").empty());
            const auto barriers = get_barriers("#c");
            ASSERT_EQ(barriers.size(), 1u);
            EXPECT_EQ(barriers[0].before, ResourceState::ShaderWrite);
            EXPECT_EQ(barriers[0].after, ResourceState::ShaderWrite);
        }

        TEST_F(RenderGraphTest, TracksMipsSeparatelyAndJoinsEqualOnes) {
            ASSERT_TRUE(run([&] {
                const TextureRef color = m_graph->create_texture("mips", MIPS);
                add_pass("#0", [&](PassBuilder& pass) { pass.write(color, COMPUTE, {.mip_count = 1}); });
                m_graph->add_pass(
                    "1",
                    [&](PassBuilder& pass) {
                        pass.read(color, COMPUTE, {.base_mip = 0, .mip_count = 1});
                        pass.write(color, COMPUTE, {.base_mip = 1, .mip_count = 1});
                    },
                    [color](PassContext& context) {
                        const auto source      = context.get_view(color, {.base_mip = 0, .mip_count = 1});
                        const auto destination = context.get_view(color, {.base_mip = 1, .mip_count = 1});
                        EXPECT_TRUE(source && destination);
                        EXPECT_NE(source, destination);
                        EXPECT_NE(context.get_shader_index(color, {.mip_count = 1}).value, 0u);
                        context.get_command_buffer().begin_region("#1");
                        context.get_command_buffer().end_region();
                    }
                );
                add_pass("#read", [&](PassBuilder& pass) {
                    pass.read(color, PIXEL, {.mip_count = 2});
                    pass.keep();
                });
            }));

            const auto second = get_barriers("#1");
            ASSERT_EQ(second.size(), 2u);
            EXPECT_EQ(second[0].texture_range.base_mip, 0u);
            EXPECT_EQ(second[0].texture_range.mip_count, 1u);
            EXPECT_EQ(second[0].after_stages, COMPUTE | PIXEL);
            EXPECT_EQ(second[1].texture_range.base_mip, 1u);
            const auto third = get_barriers("#read");
            ASSERT_EQ(third.size(), 1u);
            EXPECT_EQ(third[0].texture_range.base_mip, 1u);
        }

        TEST_F(RenderGraphTest, JoinsMipsAndLayersIntoOneBarrier) {
            ASSERT_TRUE(run([&] {
                TextureDesc desc       = MIPS;
                desc.layer_count       = 3;
                const TextureRef color = m_graph->create_texture("array", desc);
                add_pass("#write", [&](PassBuilder& pass) { pass.write(color, COMPUTE); });
                add_pass("#read", [&](PassBuilder& pass) {
                    pass.read(color, PIXEL, {.base_mip = 1, .mip_count = 2, .base_layer = 1, .layer_count = 2});
                    pass.keep();
                });
            }));
            const auto barriers = get_barriers("#read");
            ASSERT_EQ(barriers.size(), 1u);
            EXPECT_EQ(barriers[0].texture_range.base_mip, 1u);
            EXPECT_EQ(barriers[0].texture_range.mip_count, 2u);
            EXPECT_EQ(barriers[0].texture_range.base_layer, 1u);
            EXPECT_EQ(barriers[0].texture_range.layer_count, 2u);
            EXPECT_EQ(get_barriers("#write").size(), 1u);
        }

        TEST_F(RenderGraphTest, RemovesPassesWithoutReaders) {
            const auto output = create_texture(rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled);
            ASSERT_TRUE(run([&] {
                const TextureRef used   = m_graph->create_texture("used", COLOR);
                const TextureRef unused = m_graph->create_texture("unused", COLOR);
                const TextureRef target = m_graph->import_texture(
                    "output",
                    output,
                    {.after = ResourceState::ShaderRead, .after_stages = PIXEL}
                );
                add_pass("#used", [&](PassBuilder& pass) { pass.render_target(0, used, LoadOp::Clear); });
                add_pass("#unused", [&](PassBuilder& pass) {
                    pass.read(used, PIXEL);
                    pass.render_target(0, unused, LoadOp::Clear);
                });
                add_pass("#output", [&](PassBuilder& pass) {
                    pass.read(used, PIXEL);
                    pass.render_target(0, target, LoadOp::DontCare);
                });
                add_pass("#kept", [](PassBuilder& pass) { pass.keep(); });
                add_pass("#empty", [](PassBuilder&) {});
            }));
            EXPECT_TRUE(has_run("#used"));
            EXPECT_FALSE(has_run("#unused"));
            EXPECT_TRUE(has_run("#output"));
            EXPECT_TRUE(has_run("#kept"));
            EXPECT_FALSE(has_run("#empty"));
            EXPECT_EQ(m_graph->get_stats().removed_pass_count, 2u);
            EXPECT_EQ(m_graph->get_stats().texture_count, 1u);
            const auto final = get_barriers(nullptr);
            ASSERT_EQ(final.size(), 1u);
            EXPECT_EQ(final[0].after, ResourceState::ShaderRead);
            m_device->destroy(output);
        }

        TEST_F(RenderGraphTest, ReusesTexturesAndOrdersTheirUsers) {
            const auto build = [&] {
                const TextureRef a = m_graph->create_texture("a", COLOR);
                const TextureRef b = m_graph->create_texture("b", COLOR);
                const TextureRef c = m_graph->create_texture("c", COLOR);
                add_pass("#a", [&](PassBuilder& pass) { pass.render_target(0, a, LoadOp::Clear); });
                add_pass("#b", [&](PassBuilder& pass) {
                    pass.read(a, PIXEL);
                    pass.render_target(0, b, LoadOp::Clear);
                });
                add_pass("#c", [&](PassBuilder& pass) {
                    pass.read(b, PIXEL);
                    pass.render_target(0, c, LoadOp::Clear);
                });
                add_pass("#end", [&](PassBuilder& pass) {
                    pass.read(c, PIXEL);
                    pass.keep();
                });
            };
            ASSERT_TRUE(run(build));
            EXPECT_EQ(m_graph->get_stats().texture_count, 3u);
            EXPECT_EQ(m_graph->get_stats().reused_texture_count, 1u);
            EXPECT_EQ(m_graph->get_stats().pool_memory, 2u * 64 * 32 * 4);
            EXPECT_EQ(m_device->created_count, 2u);
            const auto barriers = get_barriers("#c");
            ASSERT_EQ(barriers.size(), 2u);
            EXPECT_EQ(barriers[1].before, ResourceState::ShaderRead);
            EXPECT_EQ(barriers[1].before_stages, Flags<ShaderStage>(PIXEL));
            EXPECT_EQ(barriers[1].after, ResourceState::RenderTarget);
            EXPECT_TRUE(barriers[1].discard);

            const u64 allocations = memory::get_allocation_sequence();
            ASSERT_TRUE(m_device->begin_frame());
            m_graph->begin();
            build();
            ASSERT_TRUE(m_graph->compile());
            EXPECT_EQ(memory::get_allocation_sequence(), allocations);
            m_graph->record_all(0);
            ASSERT_TRUE(m_graph->submit());
            m_device->end_frame();
            EXPECT_EQ(m_device->created_count, 2u);
            // The pool remembers the state across frames.
            const auto first = get_barriers("#a");
            ASSERT_EQ(first.size(), 1u);
            EXPECT_EQ(first[0].before, ResourceState::ShaderRead);
            EXPECT_TRUE(first[0].discard);

            for (u32 frame = 0; frame < 8; ++frame) {
                EXPECT_NE(m_graph->get_stats().pool_memory, 0u);
                ASSERT_TRUE(run([] {}));
            }
            ASSERT_TRUE(run([] {}));
            EXPECT_EQ(m_graph->get_stats().pool_memory, 0u);
        }

        TEST_F(RenderGraphTest, ReplacesUnusedTexturesOfAFullPool) {
            RenderGraph graph(m_allocator, *m_device);
            ASSERT_TRUE(graph.initialize({.max_textures = 2, .max_buffers = 2}));
            const auto run_with = [&](std::initializer_list<u32> sizes) {
                static_cast<void>(m_device->begin_frame());
                graph.begin();
                graph.add_pass(
                    "pass",
                    [&](PassBuilder& pass) {
                        for (const u32 size : sizes) {
                            TextureDesc desc = COLOR;
                            desc.extent      = {size, size};
                            pass.write(graph.create_texture("texture", desc), COMPUTE);
                            pass.write(graph.create_buffer("buffer", {.size = size}), COMPUTE);
                        }

                        pass.keep();
                    },
                    [](PassContext&) {}
                );
                const Status status = graph.compile();
                if (status) {
                    graph.record_all(0);
                    EXPECT_TRUE(graph.submit());
                }

                m_device->end_frame();
                return status;
            };
            for (u32 size = 16; size < 32; ++size) {
                EXPECT_TRUE(run_with({size, size + 1})) << size;
            }

            EXPECT_EQ(run_with({64, 65, 66}), StatusCode::OutOfCapacity);
            EXPECT_TRUE(run_with({64, 65}));
        }

        TEST_F(RenderGraphTest, ServesSmallerBufferFromLargerOne) {
            ASSERT_TRUE(run([&] {
                for (const auto& [name, size] : {std::pair("#large", 1024), {"#small", 512}}) {
                    const BufferRef buffer = m_graph->create_buffer(name, {.size = static_cast<u64>(size)});
                    add_pass(name, [&](PassBuilder& pass) {
                        pass.write(buffer, COMPUTE);
                        pass.keep();
                    });
                }
            }));
            EXPECT_EQ(m_device->created_count, 1u);
            EXPECT_EQ(get_barriers("#small").size(), 1u);
        }

        TEST_F(RenderGraphTest, LeavesImportsInTheirFinalState) {
            const auto       history = create_texture(rhi::TextureUsage::Writable | rhi::TextureUsage::Sampled);
            const ImportDesc discarded{
                .before        = ResourceState::ShaderRead,
                .after         = ResourceState::ShaderRead,
                .before_stages = PIXEL,
                .after_stages  = PIXEL | COMPUTE,
                .discard       = true,
            };
            ASSERT_TRUE(run([&] {
                const TextureRef texture = m_graph->import_texture("history", history, discarded);
                add_pass("#write", [&](PassBuilder& pass) { pass.write(texture, COMPUTE); });
                add_pass("#read", [&](PassBuilder& pass) {
                    pass.read(texture, PIXEL);
                    pass.keep();
                });
            }));
            const auto first = get_barriers("#write");
            ASSERT_EQ(first.size(), 1u);
            EXPECT_EQ(first[0].before, ResourceState::ShaderRead);
            EXPECT_TRUE(first[0].discard);
            const auto second = get_barriers("#read");
            ASSERT_EQ(second.size(), 1u);
            EXPECT_EQ(second[0].after_stages, PIXEL | COMPUTE);
            EXPECT_TRUE(get_barriers(nullptr).empty());

            // Its owner reports a change, so the next import matches.
            m_graph->set_known_state(history, ResourceState::ShaderWrite, COMPUTE);
            ASSERT_TRUE(run([&] {
                static_cast<void>(m_graph->import_texture(
                    "history",
                    history,
                    {
                        .before        = ResourceState::ShaderWrite,
                        .after         = ResourceState::ShaderRead,
                        .before_stages = COMPUTE,
                        .after_stages  = PIXEL,
                    }
                ));
            }));
            EXPECT_EQ(get_barriers(nullptr).size(), 1u);
            m_device->destroy(history);
        }

        TEST_F(RenderGraphTest, SetsUpRendering) {
            ASSERT_TRUE(run([&] {
                const TextureRef color = m_graph->create_texture("color", COLOR);
                const TextureRef depth = m_graph->create_texture("depth", DEPTH);
                add_pass("#depth", [&](PassBuilder& pass) {
                    pass.depth_target(depth, DepthAccess::ReadWrite, LoadOp::Clear);
                });
                add_pass("#color", [&](PassBuilder& pass) {
                    pass.depth_target(depth, DepthAccess::ReadOnly, LoadOp::Load);
                    pass.read(depth, PIXEL);
                    pass.render_target(0, color, LoadOp::Clear);
                    pass.keep();
                });
            }));
            const char* expected[] = {"begin", "viewport 64", "scissor 64", "#color", "end"};
            const auto& commands   = m_device->submitted;
            ASSERT_GE(commands.size(), std::size(expected));
            for (usize i = 0; i < std::size(expected); ++i) {
                EXPECT_EQ(commands[commands.size() - std::size(expected) + i].name, expected[i]);
            }

            const auto barriers = get_barriers("#color");
            ASSERT_EQ(barriers.size(), 2u);
            EXPECT_EQ(barriers[0].after, ResourceState::DepthRead | ResourceState::ShaderRead);
        }

        TEST_F(RenderGraphTest, RecordsTheSameCommandsOnSeveralThreads) {
            std::vector<Command> expected;
            for (const u32 batch_count : {1u, 1u, 3u}) {
                ASSERT_TRUE(m_device->begin_frame());
                m_graph->begin();
                const BufferRef data = m_graph->create_buffer("data", DATA);
                for (const char* name : {"#1", "#2", "#3", "#4", "#5"}) {
                    add_pass(name, [&](PassBuilder& pass) {
                        pass.write(data, COMPUTE);
                        pass.keep();
                    });
                    add_pass("#unused", [](PassBuilder&) {});
                }

                ASSERT_TRUE(m_graph->compile({.max_batch_count = batch_count}));
                ASSERT_EQ(m_graph->get_batch_count(), batch_count);
                std::vector<std::thread> threads;
                for (u32 batch = batch_count; batch-- > 0;) {
                    threads.emplace_back([this, batch] { m_graph->record(batch, batch); });
                }
                for (std::thread& thread : threads) {
                    thread.join();
                }

                EXPECT_TRUE(m_graph->submit());
                m_device->end_frame();
                if (batch_count == 3) {
                    EXPECT_TRUE(std::ranges::equal(m_device->submitted, expected, is_equal));
                }
                expected = m_device->submitted;
            }
        }

        class SmallDeviceTest : public RenderGraphTest {
        protected:
            void SetUp() override { initialize(0, 2); }
        };

        TEST_F(SmallDeviceTest, BuildsSmallerGraphAfterFailure) {
            const auto       output = create_texture(rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled);
            const ImportDesc import{.after = ResourceState::ShaderRead, .after_stages = PIXEL};
            ASSERT_TRUE(m_device->begin_frame());
            m_graph->begin();
            const TextureRef target = m_graph->import_texture("output", output, import);
            const TextureRef first  = m_graph->create_texture("first", COLOR);
            const TextureRef second = m_graph->create_texture("second", COLOR);
            add_pass("#all", [&](PassBuilder& pass) {
                pass.write(first, COMPUTE);
                pass.write(second, COMPUTE);
                pass.copy_destination(target);
            });
            EXPECT_EQ(m_graph->compile(), StatusCode::OutOfCapacity);
            EXPECT_EQ(m_graph->get_batch_count(), 0u);

            m_graph->begin();
            const TextureRef again = m_graph->import_texture("output", output, import);
            add_pass("#clear", [&](PassBuilder& pass) { pass.render_target(0, again, LoadOp::Clear); });
            ASSERT_TRUE(m_graph->compile());
            m_graph->record_all(0);
            EXPECT_TRUE(m_graph->submit());
            m_device->end_frame();
            EXPECT_FALSE(has_run("#all"));
            const auto barriers = get_barriers("#clear");
            ASSERT_EQ(barriers.size(), 1u);
            EXPECT_TRUE(barriers[0].before.empty());
            m_device->destroy(output);
        }

        TEST_F(SmallDeviceTest, KeepsTheFirstPassesAfterFailure) {
            const auto output = create_texture(
                rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination
            );
            const ImportDesc import{.after = ResourceState::ShaderRead, .after_stages = PIXEL};
            ASSERT_TRUE(m_device->begin_frame());
            m_graph->begin();
            const TextureRef target = m_graph->import_texture("output", output, import);
            const TextureRef first  = m_graph->create_texture("first", COLOR);
            const TextureRef second = m_graph->create_texture("second", COLOR);
            add_pass("#upload", [&](PassBuilder& pass) { pass.copy_destination(target); });
            const u32 kept = m_graph->get_pass_count();
            add_pass("#large", [&](PassBuilder& pass) {
                pass.write(first, COMPUTE);
                pass.write(second, COMPUTE);
                pass.copy_destination(target);
            });
            EXPECT_EQ(m_graph->compile(), StatusCode::OutOfCapacity);

            m_graph->restore(kept);
            EXPECT_EQ(m_graph->get_pass_count(), 1u);
            add_pass("#clear", [&](PassBuilder& pass) { pass.render_target(0, target, LoadOp::Load); });
            ASSERT_TRUE(m_graph->compile());
            m_graph->record_all(0);
            EXPECT_TRUE(m_graph->submit());
            m_device->end_frame();
            EXPECT_TRUE(has_run("#upload"));
            EXPECT_FALSE(has_run("#large"));
            const auto barriers = get_barriers("#clear");
            ASSERT_EQ(barriers.size(), 1u);
            EXPECT_EQ(barriers[0].before, ResourceState::CopyDestination);
            m_device->destroy(output);
        }

        class LostDeviceTest : public RenderGraphTest {
        protected:
            void SetUp() override { initialize(1, 64); }
        };

        TEST_F(LostDeviceTest, ReportsLossFromSubmission) {
            EXPECT_EQ(run([&] { add_pass("#kept", [](PassBuilder& pass) { pass.keep(); }); }), StatusCode::DeviceLost);
        }

#if WG_ENABLE_ASSERTS && GTEST_HAS_DEATH_TEST
        using RenderGraphDeathTest = RenderGraphTest;

        TEST_F(RenderGraphDeathTest, RejectsWrongUse) {
            const auto       exits   = ::testing::ExitedWithCode(EXIT_FAILURE);
            const auto       texture = create_texture(rhi::TextureUsage::Sampled | rhi::TextureUsage::RenderTarget);
            const ImportDesc import{.after = ResourceState::ShaderRead, .after_stages = PIXEL};
            ASSERT_TRUE(run([&] { static_cast<void>(m_graph->import_texture("history", texture, import)); }));
            const TextureRef old = [&] {
                m_graph->begin();
                return m_graph->create_texture("old", COLOR);
            }();
            ASSERT_TRUE(m_device->begin_frame());
            m_graph->begin();
            const TextureRef color = m_graph->create_texture("color", COLOR);

            EXPECT_EXIT(static_cast<void>(m_graph->import_texture("history", texture, import)), exits, "");
            EXPECT_EXIT(add_pass("reader", [&](PassBuilder& pass) { pass.read(old, PIXEL); }), exits, "");
            EXPECT_EXIT(
                add_pass(
                    "conflict",
                    [&](PassBuilder& pass) {
                        pass.read(color, PIXEL);
                        pass.render_target(0, color, LoadOp::Clear);
                    }
                ),
                exits,
                ""
            );
            EXPECT_EXIT(
                {
                    add_pass("reader", [&](PassBuilder& pass) {
                        pass.read(color, PIXEL);
                        pass.keep();
                    });
                    static_cast<void>(m_graph->compile());
                },
                exits,
                ""
            );
            EXPECT_EXIT(
                {
                    m_graph->add_pass(
                        "resolver",
                        [](PassBuilder& pass) { pass.keep(); },
                        [color](PassContext& context) { static_cast<void>(context.get_texture(color)); }
                    );
                    static_cast<void>(m_graph->compile());
                    m_graph->record_all(0);
                },
                exits,
                ""
            );
            EXPECT_EXIT(
                {
                    const TextureRef mips = m_graph->create_texture("mips", MIPS);
                    m_graph->add_pass(
                        "part",
                        [&](PassBuilder& pass) {
                            pass.write(mips, COMPUTE, {.mip_count = 1});
                            pass.keep();
                        },
                        [mips](PassContext& context) { static_cast<void>(context.get_view(mips)); }
                    );
                    static_cast<void>(m_graph->compile());
                    m_graph->record_all(0);
                },
                exits,
                ""
            );
            m_device->end_frame();
            m_device->destroy(texture);
        }
#endif

    } // namespace
} // namespace wmoge::rdg::test
