// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/asset/asset_services.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ddc/cache_source.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/ecs/query.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/ecs/world_run.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/io_services.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/jobs/jobs_services.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/scene_tools/scene_document.hpp>
#include <wmoge/scene_tools/scene_types.hpp>
#include <wmoge/schema/schema_services.hpp>
#include <wmoge/world/region.hpp>
#include <wmoge/world/scene_assets.hpp>
#include <wmoge/world/spawn.hpp>
#include <wmoge/world/world_manager.hpp>
#include <wmoge/world/world_services.hpp>
#include <wmoge/world/world_systems.hpp>
#include <wmoge/world_test/fixture_source.generated.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace wmoge::world_test {

    using namespace world;
    using scene_tools::SceneFileKind;
    using serialization_tools::Diagnostics;

    /** @brief World data with everything that systems of the tests see and do. */
    struct Journal {
        static constexpr StringView NAME = "wmoge.world_test.Journal";

        std::vector<StringId>                                          activated; ///< Regions in order.
        std::function<void(ecs::Context&)>                             action;    ///< Runs once in the next tick.
        std::function<void(const std::function<void(RegionRequest)>&)> request;   ///< Sends messages in the next tick.
    };

    class TextSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override {
            text.append(message.text);
            text.push_back('\n');
        }

        std::string text;
    };

    [[nodiscard]] inline std::string id_text(u8 value) {
        constexpr char DIGITS[] = "0123456789abcdef";
        return std::string{DIGITS[value >> 4], DIGITS[value & 15]} + "000000-0000-4000-8000-000000000000";
    }

    [[nodiscard]] inline asset::AssetId make_id(u8 value) {
        Uuid id;
        id.bytes[0] = value;
        id.bytes[6] = 0x40;
        id.bytes[8] = 0x80;
        return asset::AssetId(id);
    }

    /** @brief Cooks a project and runs worlds with it, like an application would. */
    class WorldTest : public ::testing::Test {
    protected:
        void SetUp() override {
            m_sequence = memory::get_allocation_sequence();
            ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
            ASSERT_TRUE(m_files.initialize({.max_files = 64}));
            char       buffer[1'024];
            const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
            ASSERT_TRUE(folder.is_ok());
            m_folder = std::filesystem::path(std::u8string(folder.value().begin(), folder.value().end()))
                       / "wmoge_world_tests_data" / ::testing::UnitTest::GetInstance()->current_test_info()->name();
            std::filesystem::remove_all(m_folder);
            const std::u8string native = m_folder.u8string();
            ASSERT_TRUE(m_files.add_root(
                {.name              = "project",
                 .folder            = std::string(native.begin(), native.end()),
                 .access            = io::RootAccess::ReadWrite,
                 .create_if_missing = true}
            ));
            write_project();
        }

        void TearDown() override {
            stop();
            m_files.shutdown();
            std::filesystem::remove_all(m_folder);
            log::shutdown();
            EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
        }

        void write(const std::string& name, const std::string& text) {
            const Span<const char> data(text);
            ASSERT_TRUE(m_files.write_file("project:/assets/" + name, std::as_bytes(data)));
        }

        void write_scene_file(SceneFileKind kind, const std::string& name, u8 id, const std::string& data) {
            write(
                name,
                "type: " + std::string(scene_tools::get_type_name(kind)) + "\nid: " + id_text(id)
                    + "\nversion: 1\ndata:\n" + data
            );
        }

        /** @brief Return a list of nodes with a mesh. */
        [[nodiscard]] static std::string make_nodes(u32 count, u8 model) {
            std::string text = "  nodes:\n";
            for (u32 i = 1; i <= count; ++i) {
                text += "    - { id: " + std::to_string(i) + ", transform: { translation: [" + std::to_string(i)
                        + ", 0, 0] }, components: { wmoge.world_test.Mesh: { mesh: " + id_text(model) + " } } }\n";
            }

            return text;
        }

        /**
         * @brief Write the models 20 to 22, the door 2, the regions `lobby`, `basement` and `attic`, and a scene.
         * The lobby holds a door and loads at the start, the basement has 100 nodes, the attic 1200 and the hall none.
         */
        virtual void write_project() {
            for (const u8 model : {u8{20}, u8{21}, u8{22}}) {
                write(
                    std::to_string(model) + ".wgmodel",
                    "type: wmoge.world_test.Model\nid: " + id_text(model)
                        + "\nversion: 1\ndata: { value: " + std::to_string(model) + " }\n"
                );
            }

            write_scene_file(SceneFileKind::Prefab, "door.wgprefab", 2, R"(  nodes:
    - { id: 1, components: { wmoge.world_test.Door: { panel: 2 } } }
    - { id: 2, parent: 1, transform: { translation: [0, 1, 0] },
        components: { wmoge.world_test.Mesh: { mesh: )" + id_text(20) + R"( } } }
    - { id: 3, parent: 2, components: { wmoge.world_test.Timer: { value: 5 } } }
)");
            write_scene_file(
                SceneFileKind::Region,
                "scenes/hospital/lobby.wgregion",
                10,
                "  nodes:\n    - { id: 1, prefab: " + id_text(2) + ", transform: { translation: [7, 0, 0] } }\n"
            );
            write_scene_file(SceneFileKind::Region, "scenes/hospital/basement.wgregion", 11, make_nodes(100, 21));
            write_scene_file(SceneFileKind::Region, "scenes/hospital/attic.wgregion", 12, make_nodes(1'200, 22));
            write_scene_file(SceneFileKind::Region, "scenes/hospital/hall.wgregion", 14, "  nodes: []\n");
            write_scene_file(SceneFileKind::Scene, "scenes/hospital/scene.wgscene", 13, R"(  light_groups: [ward, exits]
  regions:
    - { name: hall, file: )" + id_text(14) + R"( }
    - { name: lobby, file: )" + id_text(10) + R"(, load: Start }
    - { name: basement, file: )" + id_text(11) + R"( }
    - { name: attic, file: )" + id_text(12) + R"( }
  nodes:
    - { id: 1, components: { wmoge.world_test.Timer: { value: 1000 } } }
)");
            write("game.wgroots", "scenes: [ hospital ]\nassets: [ { name: door, path: door.wgprefab } ]\n");
        }

        /** @brief Cook the project and start all services. */
        void start(const WorldManagerDesc& desc = {}, const std::function<void()>& before_start = {}) {
            cook();
            if (before_start) {
                before_start();
            }

            Diagnostics diagnostics;
            m_source = std::make_unique<ddc::CacheSource>();
            ASSERT_TRUE(m_source->open(m_result.assets.entries, m_result.names, diagnostics))
                << diagnostics.to_string();
            ASSERT_TRUE(schema::register_world(m_types));
            ASSERT_TRUE(schema::register_world_test(m_types));

            di::ServiceRegistry services(m_allocator);
            ASSERT_TRUE(services.initialize({}));
            ASSERT_TRUE(m_async_io.initialize({}));
            services.bind<io::FileSystem>().to_instance(m_files);
            services.bind<io::AsyncIo>().to_instance(m_async_io);
            services.bind<schema::TypeRegistry>().to_instance(m_types);
            jobs::JobSystemDesc workers;
            workers.background_worker_count = 2u;
            jobs::register_services(services, workers);
            world::register_services(services, desc, {});
            asset::register_services(services, {.source = m_source.get()});
            services.require<WorldManager>();
            services.require<asset::AssetSystem>();
            services.require<asset::LoaderRegistry>();
            m_container = std::make_unique<di::ServiceContainer>(m_allocator);
            m_lifecycle = std::make_unique<di::ServiceLifecycle>(m_allocator);
            ASSERT_TRUE(m_container->construct(services));
            ASSERT_TRUE(m_lifecycle->initialize(services, *m_container));
            ASSERT_TRUE(m_container->get<asset::LoaderRegistry>().add_data<Model>());
            m_worlds = &m_container->get<WorldManager>();
            m_assets = &m_container->get<asset::AssetSystem>();

            m_registry = std::make_unique<ecs::Registry>(m_allocator);
            world::register_types(*m_registry);
            m_registry->add_component<Mesh>();
            m_registry->add_component<Door>();
            m_registry->add_component<Timer>();
            m_registry->add_component<Spawner>();
            m_registry->add_world_data<Journal>();
            m_registry->add("listen"_sid, &listen, {.parallel = ecs::Parallel::Single});
            m_registry->add("act"_sid, &act, {.parallel = ecs::Parallel::Single});
            m_registry->add("count_down"_sid, &count_down);
            constexpr ecs::SystemEntry TICK[] = {
                {.name = "listen"},
                {.name = "act"},
                {.name = "count_down"},
                {.name = "sync"},
                {.name = "destroy_orphans"},
                {.name = "sync"},
                {.name = "apply_region_requests"},
            };
            Result<ecs::WorldDefinition> definition =
                ecs::create_definition(*m_registry, {.name = "test", .tick = TICK});
            ASSERT_TRUE(definition);
            m_definition = std::make_unique<ecs::WorldDefinition>(std::move(definition.value()));
        }

        void stop() {
            m_lifecycle.reset();
            m_container.reset();
            m_definition.reset();
            m_registry.reset();
            m_source.reset();
            m_async_io.shutdown();
        }

        [[nodiscard]] World& create(u32 max_entities = 16'384) {
            const Result<WorldHandle> world = m_worlds->create(
                {.definition = *m_definition, .scene = m_assets->find("hospital"_sid), .max_entities = max_entities}
            );
            EXPECT_TRUE(world);
            m_last_world = world.value();
            return m_worlds->get(m_last_world);
        }

        void update() {
            m_worlds->update();
            m_assets->update();
        }

        /** @brief Run frames until the condition holds. */
        template<typename Condition>
        [[nodiscard]] bool wait_until(Condition&& condition) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (!condition()) {
                if (std::chrono::steady_clock::now() > end) {
                    return false;
                }

                update();
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }

            return true;
        }

        [[nodiscard]] bool wait_for(World& world, StringId region, RegionState state) {
            return wait_until([&] { return world.get_region_state(region) == state; });
        }

        void tick(World& world) {
            const u64 number = world.get_clock().advance(0.02, {.length = 0.02, .max_per_frame = 1}).first_tick;
            ecs::run(
                world.get_entities(),
                ecs::ListKind::Tick,
                {.delta_time = 0.02f, .tick = number, .services = m_container.get()}
            );
        }

        [[nodiscard]] static Journal& get_journal(World& world) { return world.get_entities().get_data<Journal>(); }

        SystemAllocator                       m_allocator{0};
        TextSink                              m_sink;
        std::filesystem::path                 m_folder;
        io::FileSystem                        m_files;
        io::AsyncIo                           m_async_io{m_files};
        cooking::ContentCookResult            m_result;
        std::unique_ptr<ddc::CacheSource>     m_source;
        const schema::Type*                   m_type_storage[64] = {};
        schema::TypeRegistry                  m_types{m_type_storage};
        std::unique_ptr<di::ServiceContainer> m_container;
        std::unique_ptr<di::ServiceLifecycle> m_lifecycle;
        std::unique_ptr<ecs::Registry>        m_registry;
        std::unique_ptr<ecs::WorldDefinition> m_definition;
        WorldManager*                         m_worlds = nullptr;
        asset::AssetSystem*                   m_assets = nullptr;
        WorldHandle                           m_last_world;
        u64                                   m_sequence = 0;

    private:
        void cook() {
            Diagnostics                    diagnostics;
            scene_tools::ComponentRegistry components;
            ASSERT_TRUE(components.add<MeshSource>(diagnostics));
            ASSERT_TRUE(components.add<DoorSource>(diagnostics));
            ASSERT_TRUE(components.add<Timer>(diagnostics));
            ASSERT_TRUE(components.add<SpawnerSource>(diagnostics));
            const scene_tools::SceneTypes  scene_types(components);
            asset_tools::AssetTypeRegistry types;
            asset_tools::ImporterRegistry  importers;
            cooking::ProcessorRegistry     processors;
            ASSERT_TRUE(scene_types.add_to(types, processors, diagnostics));
            ASSERT_TRUE(types.add<ModelSource>("wgmodel", diagnostics));
            jobs::JobSystem     workers;
            jobs::JobSystemDesc workers_desc;
            workers_desc.worker_mode        = jobs::WorkerMode::Shared;
            workers_desc.frame_worker_count = 3u;
            workers_desc.allow_blocking_io  = true;
            ASSERT_TRUE(workers.initialize(workers_desc));
            asset_tools::ProblemList problems;
            const bool               is_ok = cooking::cook_content(
                {.files         = m_files,
                 .jobs          = workers,
                 .types         = types,
                 .importers     = importers,
                 .processors    = processors,
                 .content_roots = {"project"},
                 .roots_file    = "game.wgroots",
                 .target        = "test"},
                m_result,
                problems
            );
            std::string text;
            for (const Diagnostics& problem : problems) {
                text += problem.to_string();
            }

            ASSERT_TRUE(is_ok) << text;
        }

        static void listen(ecs::Context&, ecs::Query<ecs::Receive<RegionActivated>, ecs::WriteWorld<Journal>> query) {
            query.each([&](const RegionActivated& message) {
                query.write_data<Journal>().activated.push_back(message.region);
            });
        }

        static void act(ecs::Context& context, ecs::Query<ecs::WriteWorld<Journal>, ecs::Send<RegionRequest>> query) {
            Journal& journal = query.write_data<Journal>();
            if (const auto action = std::exchange(journal.action, {})) {
                action(context);
            }

            if (const auto request = std::exchange(journal.request, {})) {
                request([&](const RegionRequest& message) { query.send_to_world(message); });
            }
        }

        static void count_down(ecs::Context&, ecs::Query<ecs::Write<Timer>> query) {
            query.each([](Timer& timer) { timer.value -= timer.value ? 1 : 0; });
        }
    };

} // namespace wmoge::world_test
