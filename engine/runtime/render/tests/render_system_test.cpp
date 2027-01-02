// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_shapes.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::render::test {
    namespace {

        /** @brief Keeps the messages to check the names of settings. */
        class MemorySink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                text.append(message.text.data(), message.text.size());
                text += '\n';
                if (message.level >= LogLevel::Error) {
                    std::printf("[log] %.*s\n", static_cast<int>(message.text.size()), message.text.data());
                    std::fflush(stdout);
                }
            }

            std::string text;
        };

        class RenderSystemTest : public ::testing::Test {
        protected:
            static constexpr u32 MAX_INSTANCES = 4096;

            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(m_registry.initialize({}));
                RenderSystemDesc desc;
                desc.settings.max_instances          = MAX_INSTANCES;
                desc.settings.max_visible_draws      = 8192;
                desc.settings.max_draw_groups        = 16;
                desc.settings.max_meshes             = 16;
                desc.settings.max_materials          = 4;
                desc.settings.max_material_instances = 16;
                desc.settings.geometry_memory_mb     = 1;
                desc.settings.upload_mb_per_frame    = 1;
                desc.settings.packet_memory_mb       = 4;
                desc.live_settings                   = &m_live_settings;
                m_registry.bind<Allocator>().to_instance(m_allocator);
                rhi::register_null_device(m_registry, {});
                rhi::register_uploader(m_registry, {.staging_size = 8 * 1024 * 1024});
                register_services(m_registry, desc);
                m_registry.require<rhi::Device>();
                m_registry.require<rhi::Uploader>();
                m_registry.require<RenderSystem>();
                ASSERT_TRUE(m_container.construct(m_registry));
                ASSERT_TRUE(m_lifecycle.initialize(m_registry, m_container));
                m_device = &m_container.get<rhi::Device>();
                m_system = &m_container.get<RenderSystem>();
                m_graph  = std::make_unique<rdg::RenderGraph>(m_allocator, *m_device);
                ASSERT_TRUE(m_graph->initialize());
                m_scene    = &m_system->get_scene(m_system->create_scene().value());
                m_mesh     = create_mesh(make_cube());
                m_material = m_system->create_engine_material({}).value();
                m_instance = m_system->create_engine_instance(m_material, {}).value();
            }

            void TearDown() override {
                m_graph.reset();
                m_lifecycle.shutdown();
                log::shutdown();
            }

            [[nodiscard]] Handle<Mesh> create_mesh(const Shape& shape, u32 slot_count = 1) {
                const MeshLodData lod = shape.get_data();
                const auto        mesh =
                    m_system->create_mesh({.bounds = shape.get_bounds(), .slot_count = slot_count, .lods = {&lod, 1}});
                EXPECT_TRUE(mesh.is_ok());
                return mesh ? mesh.value() : Handle<Mesh>();
            }

            [[nodiscard]] MeshInstanceDesc get_desc() const { return {.mesh = m_mesh, .materials = {&m_instance, 1}}; }

            [[nodiscard]] PacketWriter& get_writer(u32 worker = 0) {
                return m_scene->get_write_packet().get_writer(worker);
            }

            [[nodiscard]] InstanceHandle add() { return get_writer().add_instance(get_desc()).value(); }

            void publish_uploads() {
                auto& uploader = m_container.get<rhi::Uploader>();
                ASSERT_TRUE(uploader.flush(0));
                rhi::CommandBuffer* const commands = &m_device->acquire_command_buffer(rhi::QueueType::Graphics, 0);
                uploader.publish(*commands);
                commands->close();
                ASSERT_TRUE(m_device->submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}));
            }

            /** @brief Hand the written packet to the scene, as one frame of a game does. */
            template<typename Render>
            void run_frame(Render&& render) {
                m_scene->swap_packets();
                ASSERT_TRUE(m_device->begin_frame());
                publish_uploads();
                m_graph->begin();
                ASSERT_TRUE(m_system->begin_frame(*m_graph));
                ASSERT_TRUE(m_scene->apply(m_scene->get_read_packet(), *m_graph));
                render();
                ASSERT_TRUE(m_graph->compile());
                m_graph->record_all(0);
                ASSERT_TRUE(m_graph->submit());
                m_device->end_frame();
            }

            void run_frame() {
                run_frame([] {});
            }

            [[nodiscard]] bool has_message(StringView text) {
                log::flush();
                return m_sink.text.find(std::string_view(text.data(), text.size())) != std::string::npos;
            }

            RendererSettings                  m_live_settings;
            SystemAllocator                   m_allocator;
            MemorySink                        m_sink;
            di::ServiceRegistry               m_registry{m_allocator};
            di::ServiceContainer              m_container{m_allocator};
            di::ServiceLifecycle              m_lifecycle{m_allocator};
            rhi::Device*                      m_device = nullptr;
            RenderSystem*                     m_system = nullptr;
            RenderScene*                      m_scene  = nullptr;
            std::unique_ptr<rdg::RenderGraph> m_graph;
            Handle<Mesh>                      m_mesh;
            Handle<Material>                  m_material;
            Handle<MaterialInstance>          m_instance;
        };

        TEST_F(RenderSystemTest, UploadsOnlyChanges) {
            const InstanceHandle first  = add();
            const InstanceHandle second = add();
            EXPECT_NE(first, second);
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 2u);
            EXPECT_EQ(m_scene->get_stats().draw_set_count, 1u);
            EXPECT_GT(m_scene->get_stats().uploaded_bytes, 0u);
            EXPECT_GT(m_system->get_stats().uploaded_bytes, 0u);

            run_frame();
            EXPECT_EQ(m_scene->get_stats().uploaded_bytes, 0u);
            EXPECT_EQ(m_system->get_stats().uploaded_bytes, 0u);

            ASSERT_TRUE(get_writer().set_transform(first, make_translation({1.0f, 2.0f, 3.0f})));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().uploaded_bytes, sizeof(Affine3) + sizeof(u32));

            ASSERT_TRUE(get_writer().remove_instance(first));
            ASSERT_TRUE(get_writer().remove_instance(second));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);
            EXPECT_EQ(m_scene->get_stats().draw_set_count, 0u);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().uploaded_bytes, 0u);
        }

        TEST_F(RenderSystemTest, CollectsChangesFromSeveralThreads) {
            constexpr u32                            THREADS = 4;
            constexpr u32                            COUNT   = 500;
            std::vector<std::vector<InstanceHandle>> handles(THREADS);
            const auto                               run_threads = [&](auto&& function) {
                std::vector<std::thread> threads;
                for (u32 i = 0; i < THREADS; ++i) {
                    threads.emplace_back([&, i] { function(get_writer(i), handles[i]); });
                }

                for (std::thread& thread : threads) {
                    thread.join();
                }
            };
            run_threads([&](PacketWriter& writer, std::vector<InstanceHandle>& list) {
                for (u32 i = 0; i < COUNT; ++i) {
                    list.push_back(writer.add_instance(get_desc()).value());
                }
            });
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, THREADS * COUNT);
            EXPECT_EQ(m_scene->get_stats().draw_set_count, 1u);

            run_threads([&](PacketWriter& writer, std::vector<InstanceHandle>& list) {
                for (u32 i = 0; i < COUNT; ++i) {
                    if (i % 2 == 0) {
                        EXPECT_TRUE(writer.set_transform(list[i], make_translation({1.0f, 0.0f, 0.0f})));
                    } else {
                        EXPECT_TRUE(writer.remove_instance(list[i]));
                    }
                }
            });
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, THREADS * COUNT / 2);
        }

        TEST_F(RenderSystemTest, AcceptsAllChangesToNewObjectsInOnePacket) {
            const InstanceHandle kept    = add();
            const InstanceHandle removed = add();
            ASSERT_TRUE(get_writer().set_transform(kept, make_translation({1.0f, 0.0f, 0.0f})));
            ASSERT_TRUE(get_writer().set_custom(kept, {1.0f, 2.0f, 3.0f, 4.0f}));
            ASSERT_TRUE(get_writer().set_flags(kept, InstanceFlag::Visible));
            ASSERT_TRUE(get_writer().remove_instance(removed));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
            ASSERT_TRUE(get_writer().remove_instance(kept));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);
        }

        TEST_F(RenderSystemTest, ReportsFullSceneAndReusesEntries) {
            std::vector<InstanceHandle> handles;
            for (u32 i = 0; i < MAX_INSTANCES; ++i) {
                handles.push_back(add());
            }

            EXPECT_EQ(get_writer().add_instance(get_desc()).status(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(has_message("render.max_instances"));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, MAX_INSTANCES);

            // The entry is free after the removal was applied. The old handle stays invalid.
            ASSERT_TRUE(get_writer().remove_instance(handles[7]));
            EXPECT_EQ(get_writer().add_instance(get_desc()).status(), StatusCode::OutOfCapacity);
            run_frame();
            const InstanceHandle reused = add();
            EXPECT_EQ(static_cast<u32>(reused.hash()), static_cast<u32>(handles[7].hash()));
            EXPECT_NE(reused, handles[7]);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, MAX_INSTANCES);
        }

        TEST_F(RenderSystemTest, ReusesGeometryOnlyAfterTheGpuFinished) {
            // The index buffer of one large mesh takes more than half of its memory.
            Shape large = make_cube();
            while (large.indices.size() * sizeof(u32) < 250 * 1024) {
                large.indices.push_back(0);
                large.indices.push_back(1);
                large.indices.push_back(2);
            }

            large.submeshes[0].index_count = static_cast<u32>(large.indices.size());
            const MeshLodData  lod         = large.get_data();
            const MeshData     data{.bounds = large.get_bounds(), .lods = {&lod, 1}};
            const Handle<Mesh> mesh = create_mesh(large);
            EXPECT_EQ(m_system->create_mesh(data).status(), StatusCode::OutOfCapacity);
            EXPECT_TRUE(has_message("render.geometry_memory_mb"));
            run_frame();

            const u64 memory = m_system->get_stats().geometry_memory;
            m_system->destroy_mesh(mesh);
            EXPECT_EQ(m_system->create_mesh(data).status(), StatusCode::OutOfCapacity);
            run_frame();
            EXPECT_EQ(m_system->create_mesh(data).status(), StatusCode::OutOfCapacity);
            EXPECT_GE(m_system->get_stats().geometry_memory, memory);
            for (u32 i = 0; i < 4; ++i) {
                run_frame();
            }

            EXPECT_TRUE(m_system->create_mesh(data).is_ok());
        }

        TEST_F(RenderSystemTest, SpreadsLargeUploadsOverFrames) {
            for (u32 i = 0; i < MAX_INSTANCES; ++i) {
                MeshInstanceDesc desc = get_desc();
                desc.transform        = make_translation({static_cast<f32>(i), 0.0f, 0.0f});
                ASSERT_TRUE(get_writer().add_instance(desc));
            }

            // All instances need less than one megabyte, so a large mesh has to share the budget.
            Shape large = make_cube();
            large.indices.resize(102'300, 0);
            large.submeshes[0].index_count = static_cast<u32>(large.indices.size());
            static_cast<void>(create_mesh(large));
            const Handle<Mesh> second = create_mesh(make_quad());
            const u64          bytes  = m_system->get_stats().waiting_bytes;
            EXPECT_GT(bytes, 400u * 1000);

            run_frame();
            EXPECT_EQ(m_system->get_stats().waiting_bytes, 0u);
            EXPECT_GT(m_scene->get_stats().waiting_count, 0u);
            EXPECT_LE(m_scene->get_stats().uploaded_bytes + bytes, 1024u * 1024);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().waiting_count, 0u);
            m_system->destroy_mesh(second);
        }

        TEST_F(RenderSystemTest, KeepsChangesWithoutRendering) {
            const InstanceHandle handle = add();
            for (u32 i = 0; i < 10; ++i) {
                ASSERT_TRUE(get_writer().set_transform(handle, make_translation({static_cast<f32>(i), 0, 0})));
                static_cast<void>(add());
                run_frame();
            }

            EXPECT_EQ(m_scene->get_stats().instance_count, 11u);
            EXPECT_EQ(m_scene->get_stats().waiting_count, 0u);
        }

        TEST_F(RenderSystemTest, GroupsObjectsByMeshAndMaterial) {
            Shape shape = make_quad();
            shape.add_quad({0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
            shape.end_submesh(1);
            const Handle<Mesh>     mesh  = create_mesh(shape, 2);
            const Handle<Material> glass = m_system->create_engine_material({.blend = BlendMode::Transparent}).value();
            const Handle<MaterialInstance> second = m_system->create_engine_instance(m_material, {}).value();
            const Handle<MaterialInstance> clear  = m_system->create_engine_instance(glass, {}).value();

            // Material instances do not matter, materials do.
            const Handle<MaterialInstance> sets[][2] = {{m_instance, second}, {second, second}, {m_instance, clear}};
            std::vector<InstanceHandle>    handles;
            for (const auto& materials : sets) {
                handles.push_back(get_writer().add_instance({.mesh = mesh, .materials = materials}).value());
            }

            run_frame();
            EXPECT_EQ(m_scene->get_stats().draw_set_count, 2u);
            EXPECT_EQ(m_scene->get_stats().draw_group_count, 4u);
            ASSERT_TRUE(get_writer().remove_instance(handles[2]));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().draw_group_count, 2u);
            m_system->destroy_material_instance(clear);
            m_system->destroy_material(glass);
        }

        TEST_F(RenderSystemTest, ReportsTooManyDrawGroups) {
            // Each mesh needs its own group, and there is only room for 16.
            std::vector<Handle<Mesh>> meshes;
            for (u32 i = 0; i < 15; ++i) {
                meshes.push_back(create_mesh(make_quad()));
            }

            const auto other    = m_system->create_engine_material({.two_sided = true}).value();
            const auto instance = m_system->create_engine_instance(other, {}).value();
            for (const Handle<Mesh> mesh : meshes) {
                ASSERT_TRUE(get_writer().add_instance({.mesh = mesh, .materials = {&m_instance, 1}}));
            }

            static_cast<void>(add());
            const InstanceHandle lost =
                get_writer().add_instance({.mesh = m_mesh, .materials = {&instance, 1}}).value();
            run_frame();
            EXPECT_TRUE(has_message("render.max_draw_groups"));
            EXPECT_EQ(m_scene->get_stats().instance_count, 16u);

            // The handle of the lost object can still be used.
            ASSERT_TRUE(get_writer().set_transform(lost, {}));
            ASSERT_TRUE(get_writer().set_flags(lost, {}));
            run_frame();
            ASSERT_TRUE(get_writer().remove_instance(lost));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 16u);
        }

        TEST_F(RenderSystemTest, RejectsDamagedMeshes) {
            const auto create = [&](auto&& change) {
                Shape shape = make_quad();
                u32   slots = 1;
                change(shape, slots);
                const MeshLodData lod = shape.get_data();
                return m_system
                    ->create_mesh({.bounds = make_quad().get_bounds(), .slot_count = slots, .lods = {&lod, 1}})
                    .status();
            };
            EXPECT_TRUE(create([](Shape&, u32&) {}));
            EXPECT_EQ(create([](Shape& shape, u32&) { shape.indices[2] = 4; }), StatusCode::InvalidArgument);
            EXPECT_EQ(create([](Shape& shape, u32&) { shape.vertices.pop_back(); }), StatusCode::InvalidArgument);
            EXPECT_EQ(
                create([](Shape& shape, u32&) { shape.submeshes[0].index_count = 9; }),
                StatusCode::InvalidArgument
            );
            EXPECT_EQ(create([](Shape& shape, u32&) { shape.submeshes[0].slot = 1; }), StatusCode::InvalidArgument);
            EXPECT_EQ(create([](Shape&, u32& slots) { slots = 33; }), StatusCode::InvalidArgument);
        }

        TEST_F(RenderSystemTest, DrawsOneSceneWithTwoRenderers) {
            const RenderTarget   target{.width = 64, .height = 32, .format = rhi::Format::Rgba8Unorm};
            const RendererHandle first  = m_system->create_renderer({.target = target}).value();
            const RendererHandle second = m_system->create_renderer({.target = target}).value();
            EXPECT_EQ(
                m_system->create_renderer({.implementation = "missing"_sid, .target = target}).status(),
                StatusCode::NotFound
            );

            static_cast<void>(add());
            const PostProcessSettings post_process;
            const auto                render = [&] {
                for (const RendererHandle renderer : {first, second}) {
                    const rdg::TextureRef image =
                        m_graph->create_texture("image", {.format = target.format, .extent = {64, 32}});
                    ASSERT_TRUE(m_system->get_renderer(renderer).render({
                        .graph        = *m_graph,
                        .scene        = *m_scene,
                        .target       = image,
                        .camera       = {.world_from_camera = make_translation({0.0f, 0.0f, 5.0f})},
                        .time         = {},
                        .post_process = post_process,
                    }));
                    m_graph->add_pass(
                        "keep",
                        [&](rdg::PassBuilder& pass) {
                            pass.read(image, rhi::ShaderStage::Pixel);
                            pass.keep();
                        },
                        [](rdg::PassContext&) {}
                    );
                }
            };
            run_frame(render);
            run_frame(render);
            const u64 allocations = memory::get_allocation_sequence();
            run_frame(render);
            EXPECT_EQ(memory::get_allocation_sequence(), allocations);

            // Depth, forward, tone mapping, copy and the reader of each image.
            EXPECT_EQ(m_graph->get_stats().pass_count, 10u);
            EXPECT_EQ(m_scene->get_stats().uploaded_bytes, 0u);

            m_system->destroy_renderer(first);
            run_frame();
        }

        TEST_F(RenderSystemTest, DeferredRendererAddsItsPasses) {
            const RenderTarget   target{.width = 64, .height = 32, .format = rhi::Format::Rgba8Unorm};
            const RendererHandle renderer =
                m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
            static_cast<void>(add());
            PostProcessSettings post_process;
            const auto          render = [&] {
                const rdg::TextureRef image =
                    m_graph->create_texture("image", {.format = target.format, .extent = {64, 32}});
                ASSERT_TRUE(m_system->get_renderer(renderer).render({
                    .graph        = *m_graph,
                    .scene        = *m_scene,
                    .target       = image,
                    .camera       = {.world_from_camera = make_translation({0.0f, 0.0f, 5.0f})},
                    .time         = {},
                    .post_process = post_process,
                }));
                m_graph->add_pass(
                    "keep",
                    [&](rdg::PassBuilder& pass) {
                        pass.read(image, rhi::ShaderStage::Pixel);
                        pass.keep();
                    },
                    [](rdg::PassContext&) {}
                );
            };
            run_frame(render);
            run_frame(render);
            const u64 allocations = memory::get_allocation_sequence();
            run_frame(render);
            EXPECT_EQ(memory::get_allocation_sequence(), allocations);

            // Ambient occlusion, reflections, TAA and bloom with four sizes.
            constexpr u32 ALL_COUNT = WG_ENABLE_NON_RETAIL ? 34 : 33;
            EXPECT_EQ(m_graph->get_stats().pass_count, ALL_COUNT);

            // Disabled effects add nothing. Occluders, depth pyramid, culling, the lists of draws, G-buffer, lighting,
            // cubemaps, tone mapping, copy and the reader of the image. Other builds than Shipping read counters back.
            m_live_settings.anti_aliasing           = AntiAliasing::None;
            post_process.ambient_occlusion.strength = 0.0f;
            post_process.bloom.strength             = 0.0f;
            post_process.reflections.screen_space   = false;
            run_frame(render);
            constexpr u32 PASS_COUNT = WG_ENABLE_NON_RETAIL ? 19 : 18;
            EXPECT_EQ(m_graph->get_stats().pass_count, PASS_COUNT);
#if WG_ENABLE_NON_RETAIL
            m_system->get_debug_view().view = DebugView::BaseColor;
            run_frame(render);
            EXPECT_EQ(m_graph->get_stats().pass_count, PASS_COUNT - 2) << "Nothing uses the light";
#endif
        }

        TEST(MeshDataTest, PacksUnitVectors) {
            EXPECT_EQ(pack_normal({0.0f, 0.0f, 1.0f}), 0u);
            EXPECT_EQ(pack_normal({1.0f, 0.0f, 0.0f}), 0x0000'7FFFu);
            EXPECT_EQ(pack_normal({0.0f, -1.0f, 0.0f}), 0x8001'0000u);
            EXPECT_EQ(pack_normal({0.0f, 0.0f, -1.0f}), 0x7FFF'7FFFu);
            EXPECT_EQ(pack_tangent({0.0f, 0.0f, 1.0f, -1.0f}) & 1u, 1u);
            EXPECT_EQ(pack_tangent({1.0f, 0.0f, 0.0f, 1.0f}) & 1u, 0u);
        }

    } // namespace
} // namespace wmoge::render::test
