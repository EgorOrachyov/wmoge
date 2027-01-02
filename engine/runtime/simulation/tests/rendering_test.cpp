// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/asset_types.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/page_allocator.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/jobs/job_graph.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/render/frame_renderer.hpp>
#include <wmoge/render/render_scene.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi/uploader.hpp>
#include <wmoge/simulation/components.generated.hpp>
#include <wmoge/simulation/rendering.hpp>
#include <wmoge/simulation/simulation_systems.hpp>
#include <wmoge/world/entity_reference.hpp>
#include <wmoge/world/light_group_names.hpp>
#include <wmoge/world/scene_data.generated.hpp>
#include <wmoge/world/world_clock.hpp>
#include <wmoge/world/world_systems.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace wmoge::simulation {

    namespace {

        using ecs::Entity;

        constexpr usize WARNING_COUNT = WG_LOG_MIN_LEVEL <= 1 ? 1 : 0; ///< Shipping contains no warnings.

        class MemorySink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                text.append(message.text.data(), message.text.size());
                text += '\n';
            }

            std::string text;
        };

        /** @brief Runs the group `wmoge.render_collect` and the rendering jobs on a device without a GPU. */
        class RenderingTest : public ::testing::Test {
        protected:
            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                m_objects = std::make_unique<Objects>(m_allocator);
                create_services();
                create_world();
            }

            void TearDown() override {
                m_world.reset();
                m_objects.reset();
                log::shutdown();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            void create_services() {
                Objects& objects = *m_objects;
                ASSERT_TRUE(objects.jobs.initialize({.frame_worker_count = 3}));
                ASSERT_TRUE(objects.frame_jobs.initialize());
                ASSERT_TRUE(objects.services.initialize({}));
                objects.services.bind<Allocator>().to_instance(m_allocator);
                rhi::NullDeviceDesc device;
                device.device.needs_presentation = true;
                rhi::register_null_device(objects.services, device);
                rhi::register_uploader(objects.services, {.staging_size = 8 * 1024 * 1024});
                render::RenderSystemDesc render;
                render.settings.max_instances       = 1024;
                render.settings.geometry_memory_mb  = 1;
                render.settings.upload_mb_per_frame = 1;
                render.settings.packet_memory_mb    = 1;
                render::register_services(objects.services, render);
                objects.services.require<rhi::Device>();
                objects.services.require<rhi::Uploader>();
                objects.services.require<render::RenderSystem>();
                ASSERT_TRUE(objects.container.construct(objects.services));
                ASSERT_TRUE(objects.lifecycle.initialize(objects.services, objects.container));
                objects.device = &objects.container.get<rhi::Device>();
                m_system       = &objects.container.get<render::RenderSystem>();
                m_renderer     = &objects.renderer.emplace(
                    m_allocator,
                    *objects.device,
                    objects.container.get<rhi::Uploader>(),
                    *m_system,
                    objects.assets,
                    objects.frame_jobs
#if WG_ENABLE_NON_RETAIL
                    ,
                    nullptr
#endif
                );
                ASSERT_TRUE(m_renderer->initialize({}));
                const auto simulate = [](jobs::JobContext&, void* data) noexcept {
                    static_cast<RenderingTest*>(data)->simulate();
                };
                ASSERT_TRUE(objects.frame_jobs.add_single("simulate"_sid, simulate, {.data = this}));
                constexpr StringView    AFTER_BEGIN[]   = {"render_begin"};
                constexpr StringView    AFTER_APPLY[]   = {"render_apply"};
                constexpr StringView    AFTER_PREPARE[] = {"render_prepare"};
                constexpr StringView    AFTER_BUILD[]   = {"render_build"};
                constexpr StringView    AFTER_RECORD[]  = {"render_record"};
                const jobs::JobNodeDesc NODES[]         = {
                    {.name = "render_begin"},
                    {.name = "simulate", .after = AFTER_BEGIN},
                    {.name = "render_apply", .after = AFTER_BEGIN},
                    {.name = "render_prepare", .after = AFTER_APPLY},
                    {.name = "render_build", .after = AFTER_PREPARE},
                    {.name = "render_record", .after = AFTER_BUILD},
                    {.name = "render_submit", .after = AFTER_RECORD},
                };
                auto graph = jobs::compile(objects.frame_jobs, {.name = "frame", .nodes = NODES});
                ASSERT_TRUE(graph);
                objects.graph.emplace(std::move(graph).value());
                ASSERT_TRUE(objects.frame.initialize(*objects.graph));

                const auto swapchain = objects.device->create_swapchain(
                    {.name    = "test",
                     .surface = {.kind = rhi::SurfaceKind::Cocoa, .window = 1},
                     .width   = 64,
                     .height  = 32}
                );
                ASSERT_TRUE(swapchain);
                ASSERT_TRUE(m_renderer->open_window(swapchain.value(), "preview"_sid));
                m_swapchain = swapchain.value();

                constexpr Vec3            POSITIONS[] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
                constexpr u32             INDICES[]   = {0, 1, 2};
                render::SubmeshData       submesh{.index_count = 3};
                render::PackedVertex      vertices[3]{};
                const render::MeshLodData lod{
                    .screen_size = 1.0f,
                    .positions   = POSITIONS,
                    .attributes  = std::as_bytes(Span<const render::PackedVertex>(vertices)),
                    .indices     = INDICES,
                    .submeshes   = {&submesh, 1},
                };
                m_mesh = m_system->create_mesh({.bounds = {{0, 0, 0}, {1, 1, 0}}, .lods = {&lod, 1}}).value();
                const auto material = m_system->create_engine_material({}).value();
                for (Handle<render::MaterialInstance>& instance : m_materials) {
                    instance = m_system->create_engine_instance(material, {}).value();
                }
            }

            void create_world() {
                Objects& objects = *m_objects;
                ASSERT_TRUE(objects.pages.initialize({
                    .page_size      = ecs::WORLD_PAGE_SIZE,
                    .page_alignment = ecs::MAX_ALIGNMENT,
                    .max_pages      = 1'024,
                }));
                world::register_types(objects.types);
                simulation::register_types(objects.types);
                objects.types.add_world_data<debug_draw::DebugDraw>();
                constexpr ecs::SystemEntry FRAME[] = {
                    {.name = "collect_removed_objects"},
                    {.name = "collect_transforms"},
                    {.name = "collect_draw_transforms"},
                    {.name = "collect_meshes"},
                    {.name = "collect_lost_changes"},
                    {.name = "collect_lights"},
                    {.name = "collect_decals"},
                    {.name = "collect_fake_lights"},
                    {.name = "collect_flares"},
                    {.name = "collect_probe_volumes"},
                    {.name = "collect_reflection_probes"},
                    {.name = "collect_fog_volumes"},
                    {.name = "blend_post_process"},
                    {.name = "collect_camera"},
                    {.name = "collect_debug_draw"},
                };
                auto definition = ecs::create_definition(objects.types, {.name = "test", .frame = FRAME});
                ASSERT_TRUE(definition);
                objects.definition.emplace(std::move(definition).value());
                m_world = std::make_unique<ecs::World>(
                    *objects.definition,
                    ecs::WorldDesc{.allocator = objects.pages, .max_entities = 1'024}
                );
                m_scene_handle                        = m_system->create_scene().value();
                m_scene                               = &m_system->get_scene(m_scene_handle);
                m_world->get_data<WorldScene>().scene = m_scene;
                m_renderer->set_scene(m_scene_handle);
            }

            void simulate() noexcept {
                if (m_filled_scene) {
                    // Another scene takes all pages that are free.
                    render::PacketWriter& writer = m_filled_scene->get_write_packet().get_writer();
                    while (writer.set_custom(m_filler, {})) {
                    }
                }

                if (m_world) {
                    m_world->get_data<world::WorldTime>().time += m_delta_time;
                    ecs::run(*m_world, ecs::ListKind::Frame, {.delta_time = m_delta_time, .is_active = m_is_active});
                }
            }

            /** @brief Run a whole frame. Rendering draws what the previous one collected. */
            void run_frame(u32 width = 64, u32 height = 32) {
                ASSERT_TRUE(m_renderer->begin_frame(width, height));
                m_objects->jobs.execute(m_objects->frame);
                ASSERT_TRUE(m_renderer->end_frame());
            }

            [[nodiscard]] Entity add_object(const Vec3& position = {}) {
                const Entity entity = m_world->create();
                m_world->add(entity, world::Transform{.value = {.translation = position}});
                MeshRenderer renderer;
                renderer.mesh         = schema::AssetRef<render::Mesh>(m_mesh);
                renderer.materials[0] = schema::AssetRef<render::MaterialInstance>(m_materials[0]);
                m_world->add(entity, renderer);
                return entity;
            }

            [[nodiscard]] Entity add_camera() {
                const Entity entity = m_world->create();
                m_world->add(entity, world::Transform{.value = {.translation = {0, 0, 5}}});
                m_world->add(entity, Camera{.vertical_fov = 0.5f});
                return entity;
            }

            [[nodiscard]] render::InstanceHandle get_handle(Entity entity) const {
                return m_world->find<RenderInstance>(entity)->handle;
            }

            /** @brief Bytes of changes collected by the last frame. */
            [[nodiscard]] usize get_collected_size() const { return m_scene->get_write_packet().get_memory_size(); }

            [[nodiscard]] const auto& get_view() const { return m_scene->get_write_packet().get_view(); }

            [[nodiscard]] usize count_messages(const std::string& text) {
                log::flush();
                usize count = 0;
                for (usize i = m_sink.text.find(text); i != std::string::npos; i = m_sink.text.find(text, i + 1)) {
                    ++count;
                }

                return count;
            }

            /** @brief Destroyed in reverse order, so users come after what they use. */
            struct Objects {
                explicit Objects(Allocator& allocator)
                    : services(allocator),
                      container(allocator),
                      lifecycle(allocator),
                      frame_jobs(allocator),
                      frame(allocator),
                      types(allocator) {}

                ~Objects() {
                    if (renderer) {
                        renderer->shutdown();
                    }
                }

                rhi::Device*                    device = nullptr;
                io::FileSystem                  files;
                io::AsyncIo                     async_io{files};
                jobs::JobSystem                 jobs;
                schema::TypeRegistry            schemas{{}};
                asset::LoaderRegistry           loaders;
                asset::AssetSystem              assets{async_io, files, jobs, schemas, loaders};
                di::ServiceRegistry             services;
                di::ServiceContainer            container;
                di::ServiceLifecycle            lifecycle;
                jobs::JobRegistry               frame_jobs;
                Optional<jobs::JobGraph>        graph;
                jobs::JobGraphInstance          frame;
                Optional<render::FrameRenderer> renderer;
                PageAllocator                   pages;
                ecs::Registry                   types;
                Optional<ecs::WorldDefinition>  definition;
            };

            SystemAllocator                  m_allocator{0};
            MemorySink                       m_sink;
            std::unique_ptr<Objects>         m_objects;
            std::unique_ptr<ecs::World>      m_world;
            render::RenderSystem*            m_system       = nullptr;
            render::FrameRenderer*           m_renderer     = nullptr;
            render::RenderScene*             m_scene        = nullptr;
            render::RenderScene*             m_filled_scene = nullptr; ///< Takes all packet memory if set.
            render::InstanceHandle           m_filler;
            bool                             m_is_active = true;
            render::SceneHandle              m_scene_handle;
            rhi::SwapchainHandle             m_swapchain;
            Handle<render::Mesh>             m_mesh;
            Handle<render::MaterialInstance> m_materials[2];
            f32                              m_delta_time = 0.016f;
            u64                              m_sequence   = 0;
        };

        TEST_F(RenderingTest, StaticObjectsAreWrittenOnce) {
            const Entity entity = add_object();
            run_frame();
            EXPECT_TRUE(get_handle(entity));
            EXPECT_GT(get_collected_size(), 0u);
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);

            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
            EXPECT_EQ(get_collected_size(), 0u);

            const render::InstanceHandle handle                        = get_handle(entity);
            m_world->edit<world::Transform>(entity)->value.translation = {1, 2, 3};
            run_frame();
            EXPECT_GT(get_collected_size(), 0u);
            EXPECT_EQ(get_handle(entity), handle);
            run_frame();
            EXPECT_EQ(get_collected_size(), 0u);
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
        }

        TEST_F(RenderingTest, StaticObjectsMustNotMove) {
            const Entity entity = add_object();
            m_world->add(entity, world::Static());
            const Entity moving = add_object();
            run_frame();
            run_frame();
            m_world->edit<world::Transform>(moving)->value.translation = {1, 2, 3};
            // Marks it as changed without a difference.
            static_cast<void>(m_world->edit<world::Transform>(entity));
            run_frame();
            run_frame();
            EXPECT_EQ(count_messages("A static object has moved"), 0u);

            for (u32 i = 1; i < 3; ++i) {
                m_world->edit<world::Transform>(entity)->value.translation.x = static_cast<f32>(i);
                run_frame();
                run_frame();
                EXPECT_EQ(count_messages("A static object has moved"), WG_ENABLE_NON_RETAIL ? WARNING_COUNT : 0u);
            }
        }

        TEST_F(RenderingTest, OnlyNewAssetsReplaceTheInstance) {
            const Entity entity = add_object();
            run_frame();
            const render::InstanceHandle first           = get_handle(entity);
            m_world->edit<MeshRenderer>(entity)->visible = false;
            run_frame();
            EXPECT_EQ(get_handle(entity), first);

            m_world->edit<MeshRenderer>(entity)->materials[0] =
                schema::AssetRef<render::MaterialInstance>(m_materials[1]);
            run_frame();
            EXPECT_TRUE(get_handle(entity));
            EXPECT_NE(get_handle(entity), first);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);

            // Without a mesh, there is nothing to draw.
            m_world->edit<MeshRenderer>(entity)->mesh = {};
            run_frame();
            EXPECT_FALSE(get_handle(entity));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(RenderingTest, RemovedObjectsFreeTheirHandle) {
            const Entity entity = add_object();
            const Entity other  = add_object();
            run_frame();
            const render::InstanceHandle old = get_handle(entity);
            m_world->destroy(entity);
            m_world->remove<MeshRenderer>(other);

            // The handle stays reserved until rendering applied the removal.
            const Entity next = add_object();
            run_frame();
            EXPECT_NE(static_cast<u32>(get_handle(next).hash()), static_cast<u32>(old.hash()));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);

            // Created and destroyed between two frames, so it was never seen.
            m_world->destroy(add_object());
            run_frame();
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
            m_world->destroy(next);
            run_frame();
            run_frame();
            m_system->destroy_mesh(m_mesh);
        }

        TEST_F(RenderingTest, LightsAreSentWhenTheyChange) {
            const auto add_light = [&](LightType type, f32 intensity) {
                const Entity entity = m_world->create();
                m_world->add(entity, world::Transform{.value = {.translation = {1, 2, 3}}});
                Light light;
                light.type         = type;
                light.color        = {1.0f, 0.5f, 0.25f};
                light.intensity    = intensity;
                light.cast_shadows = true;
                m_world->add(entity, light);
                return entity;
            };
            const Entity sun    = add_light(LightType::Directional, 3.0f);
            const Entity spot   = add_light(LightType::Spot, 800.0f);
            const Entity point  = add_light(LightType::Point, 500.0f);
            const auto   get_at = [&](Entity entity) -> const RenderLight& {
                return *m_world->find<RenderLight>(entity);
            };
            run_frame();
            EXPECT_FALSE(get_at(sun).handle);
            ASSERT_TRUE(get_at(spot).handle);
            ASSERT_TRUE(get_at(point).handle);
            EXPECT_EQ(get_at(spot).desc.type, render::LightType::Spot);
            EXPECT_EQ(get_at(spot).desc.position, Vec3(1, 2, 3));
            EXPECT_TRUE(get_at(spot).desc.flags.has(render::LightFlag::CastShadow));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().light_count, 2u);
            EXPECT_EQ(get_collected_size(), 0u) << "Nothing has changed";

            const render::LightHandle handle                         = get_at(spot).handle;
            m_world->edit<world::Transform>(spot)->value.translation = {4, 2, 3};
            run_frame();
            EXPECT_GT(get_collected_size(), 0u);
            EXPECT_EQ(get_at(spot).handle, handle);
            EXPECT_EQ(get_at(spot).desc.position, Vec3(4, 2, 3));

            // Probes contain the light already.
            m_world->edit<Light>(spot)->bake = LightBake::Full;
            run_frame();
            EXPECT_FALSE(get_at(spot).handle);
            m_world->edit<Light>(spot)->bake = LightBake::Indirect;
            run_frame();
            EXPECT_TRUE(get_at(spot).handle);

            // Another type, a removed component and a destroyed entity.
            m_world->edit<Light>(spot)->type = LightType::Directional;
            m_world->destroy(point);
            run_frame();
            run_frame();
            EXPECT_EQ(m_scene->get_stats().light_count, 0u);
            EXPECT_FALSE(get_at(spot).handle);
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(RenderingTest, LightGroupsAreFoundByName) {
            auto& names = m_world->get_data<world::LightGroupNames>();
            names.add("ward");
            names.add("exits");
            const auto add_light = [&](StringId group) {
                const Entity entity = m_world->create();
                m_world->add(entity, world::Transform{});
                m_world->add(entity, Light{.light_group = group});
                return entity;
            };
            const Entity none    = add_light({});
            const Entity exit    = add_light("exits"_sid);
            const Entity unknown = add_light("kitchen"_sid);
            const auto   get     = [&](Entity entity) { return m_world->find<RenderLight>(entity)->desc.light_group; };
            run_frame();
            EXPECT_EQ(get(none), 0u);
            EXPECT_EQ(get(exit), 2u);
            EXPECT_EQ(get(unknown), 0u);
            log::flush();
            EXPECT_EQ(m_sink.text.empty(), WARNING_COUNT == 0);
            m_sink.text.clear();

            // Changing a group sends neither lamps nor meshes, and every warning appears once.
            auto& look = m_world->get_data<WorldLook>();
            look.set_light_group("exits"_sid, {1.0f, 0.5f, 0.0f}, 0.5f);
            look.set_light_group("exits"_sid, 0.0f);
            EXPECT_EQ(look.light_groups.size(), 1u);
            EXPECT_EQ(look.get_light_group("exits"_sid).brightness, 0.0f);
            EXPECT_EQ(look.get_light_group("ward"_sid).brightness, 1.0f);
            run_frame();
            EXPECT_EQ(get_collected_size(), 0u);
            log::flush();
            EXPECT_EQ(m_sink.text, "");

            look.set_light_group("kitchen"_sid, 0.0f);
            run_frame();
            run_frame();
            log::flush();
            EXPECT_EQ(static_cast<usize>(std::ranges::count(m_sink.text, '\n')), WARNING_COUNT);
            m_sink.text.clear();
            m_world->edit<Light>(unknown)->light_group = "ward"_sid;
            run_frame();
            EXPECT_EQ(get(unknown), 1u);
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(RenderingTest, ProbesAreSentWithTheSizeOfTheirComponent) {
            const std::vector<std::byte> values(8 * 3 * 8);
            const u8                     groups[] = {0};
            const auto                   probes   = m_system->create_light_probes({{2, 2, 2}, groups, values}).value();
            const world::Transform       place{.value = {.translation = {1, 2, 3}, .scale = {9.0f, 9.0f, 9.0f}}};
            ProbeVolume                  volume;
            volume.probes     = schema::AssetRef<render::LightProbes>(probes);
            volume.size       = {4.0f, 3.0f, 5.0f};
            volume.priority   = 2;
            const Entity room = m_world->create();
            m_world->add(room, place);
            m_world->add(room, volume);
            const Entity    unbaked = m_world->create();
            ReflectionProbe reflection;
            reflection.size = {4.0f, 3.0f, 5.0f};
            m_world->add(unbaked, place);
            m_world->add(unbaked, reflection);
            run_frame();
            const auto& sent = *m_world->find<RenderProbeVolume>(room);
            ASSERT_TRUE(sent.handle);
            EXPECT_EQ(sent.desc.priority, 2);
            EXPECT_EQ(sent.desc.transform[1], Vec4(0.0f, 3.0f, 0.0f, 2.0f)) << "The scale of the entity has no effect";
            EXPECT_FALSE(m_world->find<RenderReflectionProbe>(unbaked)->handle);
            m_world->get_data<world::LightGroupNames>().add("ward");
            m_world->get_data<WorldLook>().set_light_group("ward"_sid, 0.5f);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().probe_volume_count, 1u);
            EXPECT_EQ(m_scene->get_stats().reflection_probe_count, 0u);

            m_world->edit<ProbeVolume>(room)->probes = {};
            run_frame();
            EXPECT_FALSE(m_world->find<RenderProbeVolume>(room)->handle);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().probe_volume_count, 0u);
            EXPECT_EQ(m_sink.text, "");
            m_system->destroy_light_probes(probes);
        }

        TEST_F(RenderingTest, FogIsSentWhenItChanges) {
            FogVolume volume;
            volume.size         = {4.0f, 3.0f, 5.0f};
            volume.blend        = FogBlend::Remove;
            volume.density      = 0.25f;
            const Entity entity = m_world->create();
            m_world->add(entity, world::Transform{.value = {.translation = {1, 2, 3}, .scale = {2.0f, 2.0f, 2.0f}}});
            m_world->add(entity, volume);
            run_frame();
            const auto get_sent = [&]() -> const RenderFogVolume& { return *m_world->find<RenderFogVolume>(entity); };
            ASSERT_TRUE(get_sent().handle);
            EXPECT_EQ(get_sent().desc.blend, render::FogBlend::Remove);
            EXPECT_EQ(get_sent().desc.transform[1], Vec4(0.0f, 6.0f, 0.0f, 2.0f));
            m_world->edit<FogVolume>(entity)->density = 0.5f;
            run_frame();
            EXPECT_EQ(get_sent().desc.density, 0.5f);
            EXPECT_EQ(m_scene->get_stats().fog_volume_count, 1u);
            m_world->destroy(entity);
            run_frame();
            run_frame();
            EXPECT_EQ(m_scene->get_stats().fog_volume_count, 0u);
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(RenderingTest, DecalsFakeLightsAndFlaresAreSentWhenTheyChange) {
            const Handle<render::Decal>     image = m_system->create_decal({}).value();
            const Handle<render::LensFlare> lens  = m_system->create_lens_flare({}).value();
            const Entity                    door  = add_object();
            const auto                      add   = [&](const auto& component) {
                const Entity entity = m_world->create();
                m_world->add(
                    entity,
                    world::Transform{.value = {.translation = {1, 2, 3}, .scale = {2.0f, 1.0f, 0.5f}}}
                );
                m_world->add(entity, component);
                return entity;
            };
            Decal decal;
            decal.decal        = schema::AssetRef<render::Decal>(image);
            decal.priority     = -3;
            const Entity stain = add(decal);
            decal.target       = world::to_reference(door);
            const Entity hole  = add(decal);
            FakeLight    fake;
            fake.type          = FakeLightType::Spot;
            fake.color         = {1.0f, 0.5f, 0.25f};
            const Entity light = add(fake);
            Flare        flare;
            flare.flare       = schema::AssetRef<render::LensFlare>(lens);
            const Entity lamp = add(flare);
            run_frame();
            const auto& sent = *m_world->find<RenderDecal>(stain);
            ASSERT_TRUE(sent.handle);
            EXPECT_EQ(sent.desc.priority, -3);
            EXPECT_EQ(sent.desc.transform[0].x, 2.0f) << "The scale is the size of the box";
            EXPECT_FALSE(sent.desc.target);
            EXPECT_EQ(m_world->find<RenderDecal>(hole)->desc.target, m_world->find<RenderInstance>(door)->handle);
            EXPECT_EQ(m_world->find<RenderFakeLight>(light)->desc.type, render::LightType::Spot);
            EXPECT_EQ(m_world->find<RenderFlare>(lamp)->desc.position, Vec3(1, 2, 3));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().decal_count, 2u);
            EXPECT_EQ(m_scene->get_stats().fake_light_count, 1u);
            EXPECT_EQ(m_scene->get_stats().flare_count, 1u);
            EXPECT_EQ(get_collected_size(), 0u) << "Nothing has changed";

            // Without its door, a hole must not appear on the wall behind it.
            m_world->destroy(door);
            run_frame();
            EXPECT_FALSE(m_world->find<RenderDecal>(hole)->handle);
            EXPECT_TRUE(m_world->find<RenderDecal>(stain)->handle);

            m_world->edit<Decal>(stain)->decal = {};
            m_world->destroy(light);
            m_world->destroy(lamp);
            run_frame();
            run_frame();
            EXPECT_EQ(m_scene->get_stats().decal_count, 0u);
            EXPECT_EQ(m_scene->get_stats().fake_light_count, 0u);
            EXPECT_EQ(m_scene->get_stats().flare_count, 0u);
            EXPECT_EQ(m_sink.text, "");
            m_system->destroy_decal(image);
            m_system->destroy_lens_flare(lens);
        }

        TEST_F(RenderingTest, DecalsFollowTheirTarget) {
            const Handle<render::Decal> image = m_system->create_decal({}).value();
            const Entity                door  = add_object({1, 0, 0});
            const Entity                hole  = m_world->create();
            Decal                       decal;
            decal.decal  = schema::AssetRef<render::Decal>(image);
            decal.target = world::to_reference(door);
            m_world->add(hole, world::Transform{.value = {.translation = {1, 2, 0}}});
            m_world->add(hole, decal);
            run_frame();
            run_frame();
            const auto get_place = [&] { return m_world->find<RenderDecal>(hole)->desc.transform.get_translation(); };
            EXPECT_EQ(get_place(), Vec3(0, 2, 0));

            // The renderer moves the decal. Its own transform stays where it was.
            m_world->edit<world::Transform>(door)->value.translation = {5, 0, 0};
            run_frame();
            EXPECT_EQ(get_place(), Vec3(0, 2, 0));

            m_world->edit<world::Transform>(hole)->value.translation = {5, 1, 0};
            run_frame();
            EXPECT_EQ(get_place(), Vec3(0, 1, 0));
            run_frame();
            EXPECT_EQ(get_collected_size(), 0u);
            m_world->destroy(hole);
            run_frame();
            run_frame();
            m_system->destroy_decal(image);
        }

        TEST_F(RenderingTest, LostChangesAreSentAgain) {
            const Entity moved   = add_object();
            const Entity hidden  = add_object();
            const Entity removed = add_object();
            const auto   filled  = m_system->create_scene();
            ASSERT_TRUE(filled);
            m_filled_scene      = &m_system->get_scene(filled.value());
            const auto instance = m_filled_scene->get_write_packet().get_writer().add_instance(
                {.mesh = m_mesh, .materials = {m_materials, 1}}
            );
            ASSERT_TRUE(instance);
            m_filler                             = instance.value();
            render::RenderScene* const   filling = std::exchange(m_filled_scene, nullptr);
            const render::InstanceHandle old     = (run_frame(), run_frame(), get_handle(moved));
            ASSERT_EQ(m_scene->get_stats().instance_count, 3u);

            m_filled_scene                                            = filling;
            m_world->edit<world::Transform>(moved)->value.translation = {3, 0, 0};
            m_world->edit<MeshRenderer>(hidden)->visible              = false;
            m_world->destroy(removed);
            const Entity added = add_object();
            run_frame();
            EXPECT_TRUE(m_scene->get_write_packet().is_full());
            EXPECT_EQ(get_collected_size(), 0u);
            EXPECT_FALSE(get_handle(added));
            EXPECT_TRUE(m_world->find<RenderInstance>(moved)->has_lost_transform);
            EXPECT_TRUE(m_world->find<RenderInstance>(hidden)->has_lost_renderer);
            EXPECT_GT(count_messages("render.packet_memory_mb"), 0u);

            m_filled_scene = nullptr;
            for (u32 i = 0; i < 4; ++i) {
                run_frame();
            }

            EXPECT_EQ(get_handle(moved), old);
            EXPECT_TRUE(get_handle(added));
            EXPECT_FALSE(m_world->find<RenderInstance>(moved)->has_lost_transform);
            EXPECT_FALSE(m_world->find<RenderInstance>(hidden)->has_lost_renderer);
            EXPECT_EQ(m_scene->get_stats().instance_count, 3u);
            EXPECT_EQ(get_collected_size(), 0u);
            m_system->destroy_scene(filled.value());
        }

        TEST_F(RenderingTest, InactiveWorldsStillRemoveObjects) {
            const Entity entity = add_object();
            const Entity kept   = add_object();
            run_frame();
            run_frame();
            m_is_active = false;
            m_world->destroy(entity);
            m_world->edit<world::Transform>(kept)->value.translation = {3, 0, 0};
            run_frame();
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
            EXPECT_EQ(get_collected_size(), 0u);
            m_is_active = true;
            run_frame();
            EXPECT_GT(get_collected_size(), 0u) << "Nothing is skipped after the break";
        }

        TEST_F(RenderingTest, DrawnPositionsReplaceExactOnes) {
            const Entity entity = add_object();
            m_world->add(entity, DrawTransform{.value = {.translation = {5, 0, 0}}});
            run_frame();
            run_frame();
            m_world->edit<world::Transform>(entity)->value.translation = {1, 0, 0};
            run_frame();
            EXPECT_EQ(get_collected_size(), 0u);
            m_world->edit<DrawTransform>(entity)->value.translation = {6, 0, 0};
            run_frame();
            EXPECT_GT(get_collected_size(), 0u);
        }

        TEST_F(RenderingTest, HiddenWindowsKeepAllChanges) {
            m_world->get_data<ActiveCamera>().entity = add_camera();
            const Entity first                       = add_object();
            run_frame(0, 0);
            const Entity second = add_object();
            m_world->destroy(first);
            for (u32 i = 0; i < 3; ++i) {
                run_frame(0, 0);
                EXPECT_FALSE(m_renderer->get_stats().is_drawn);
            }

            EXPECT_TRUE(get_handle(second));
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
            run_frame(128, 64);
            EXPECT_TRUE(m_renderer->get_stats().is_drawn);
            EXPECT_EQ(m_objects->device->get_swapchain_info(m_swapchain).width, 128u);
        }

        TEST_F(RenderingTest, OneThreadCanRecordALargeFrame) {
            m_renderer->close_window();
            ASSERT_TRUE(m_renderer->open_window(m_swapchain, "deferred"_sid));
            m_world->get_data<ActiveCamera>().entity = add_camera();
            static_cast<void>(add_object());
            for (u32 i = 0; i < 4; ++i) {
                run_frame();
            }

            // The uploads already took one command buffer of the first thread.
            const auto& graph = m_renderer->get_stats().graph;
            EXPECT_GT(graph.pass_count, render::FrameRendererDesc{}.max_batch_count);
            EXPECT_LT(render::FrameRendererDesc{}.max_batch_count, rhi::DeviceDesc{}.max_command_buffers);
            EXPECT_LE(graph.batch_count, render::FrameRendererDesc{}.max_batch_count);
        }

        TEST_F(RenderingTest, OneCameraIsActive) {
            static_cast<void>(add_object());
            run_frame();
            run_frame();
            EXPECT_FALSE(get_view());
            EXPECT_EQ(count_messages("no active camera"), WARNING_COUNT);

            const Entity first  = add_camera();
            const Entity next   = add_camera();
            auto&        active = m_world->get_data<ActiveCamera>();
            active.entity       = first;
            run_frame();
            ASSERT_TRUE(get_view());
            EXPECT_TRUE(get_view()->camera_cut);
            EXPECT_EQ(get_view()->camera.vertical_fov, 0.5f);
            EXPECT_EQ(get_view()->camera.world_from_camera.get_translation(), Vec3(0, 0, 5));
            run_frame();
            EXPECT_FALSE(get_view()->camera_cut);
            active.entity = next;
            run_frame();
            EXPECT_TRUE(get_view()->camera_cut);
            active.is_cut = true;
            run_frame();
            EXPECT_TRUE(get_view()->camera_cut);
            run_frame();
            EXPECT_FALSE(get_view()->camera_cut);

            m_world->destroy(next);
            run_frame();
            EXPECT_FALSE(get_view());
            EXPECT_EQ(count_messages("no active camera"), 2 * WARNING_COUNT);
        }

        TEST_F(RenderingTest, ActiveScreenEffectsAreSent) {
            m_world->get_data<ActiveCamera>().entity = add_camera();
            const auto handle  = asset::to_handle<render::ScreenEffect>({.bits = (u64{1} << 32) | 3});
            auto&      effects = m_world->get_data<ScreenEffects>().effects;
            effects.push_back({.effect = handle, .strength = 0.0f, .priority = 0, .parameters = {}});
            effects.push_back({.effect = handle, .strength = 0.5f, .priority = 2, .parameters = {}});
            effects[1].parameters.push_back({.name = "amount"_sid, .value = {1.0f, 2.0f, 3.0f, 4.0f}});
            run_frame();
            const auto sent = m_scene->get_write_packet().get_screen_effects();
            ASSERT_EQ(sent.size(), 1u) << "Without strength, an effect does nothing";
            EXPECT_EQ(sent[0].effect, handle);
            EXPECT_EQ(sent[0].strength, 0.5f);
            EXPECT_EQ(sent[0].priority, 2);
            ASSERT_EQ(sent[0].parameters.size(), 1u);
            EXPECT_EQ(sent[0].parameters[0].name, "amount"_sid);
            EXPECT_EQ(sent[0].parameters[0].value, Vec4(1.0f, 2.0f, 3.0f, 4.0f));
            effects.clear();
            run_frame();
            EXPECT_TRUE(m_scene->get_write_packet().get_screen_effects().empty());
        }

        TEST_F(RenderingTest, PausedWorldsAreStillDrawn) {
            m_world->get_data<ActiveCamera>().entity = add_camera();
            run_frame();
            m_delta_time        = 0.0f;
            const Entity entity = add_object();
            run_frame();
            EXPECT_TRUE(get_view());
            EXPECT_TRUE(get_handle(entity));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 1u);
        }

        TEST_F(RenderingTest, DestroyedWorldsDropTheirPacket) {
            static_cast<void>(add_object());
            run_frame();
            m_world.reset();
            m_renderer->set_scene({});
            m_system->destroy_scene(m_scene_handle);
            run_frame();
            run_frame();

            // Nothing uses the mesh any more.
            m_system->destroy_mesh(m_mesh);
        }

        TEST_F(RenderingTest, IncompleteMaterialsHideTheObject) {
            const Entity entity    = add_object();
            auto*        renderer  = m_world->edit<MeshRenderer>(entity);
            renderer->materials[2] = renderer->materials[0];
            run_frame();
            EXPECT_FALSE(get_handle(entity));
            EXPECT_EQ(count_messages("without a material"), 1u);

            // The component cannot know how many slots the mesh has.
            m_world->edit<MeshRenderer>(entity)->materials[1] = renderer->materials[0];
            run_frame();
            EXPECT_TRUE(get_handle(entity));
            run_frame();
            EXPECT_EQ(m_scene->get_stats().instance_count, 0u);
            EXPECT_EQ(count_messages("It is not drawn"), 1u);
            m_world->destroy(entity);
            run_frame();
            run_frame();
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(RenderingTest, PacketsCopyDebugShapes) {
            auto& draw = m_world->get_data<debug_draw::DebugDraw>();
            ASSERT_TRUE(draw.reserve({.max_lines = 16, .max_shapes = 16, .max_texts = 16}));
            draw.line({0, 0, 0}, {1, 2, 3});
            draw.sphere({1, 1, 1}, 2.0f);
            draw.text({0, 1, 0}, "door {}", 7);
            run_frame();
            draw.begin_frame(0.0);
            draw.begin_frame(0.0);
            const render::FramePacket& packet = m_scene->get_write_packet();
            ASSERT_EQ(packet.get_debug_lines().size(), 1u);
            EXPECT_EQ(packet.get_debug_lines()[0].end, Vec3(1, 2, 3));
            EXPECT_EQ(packet.get_debug_shapes().size(), 1u);
            ASSERT_EQ(packet.get_debug_texts().size(), 1u);
            EXPECT_EQ(packet.get_debug_texts()[0].text.view(), StringView("door 7"));
        }
#endif

    } // namespace

} // namespace wmoge::simulation
