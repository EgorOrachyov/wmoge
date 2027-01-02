// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_shapes.hpp"

#include <wmoge/asset/asset_group.hpp>
#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/asset/package_source.hpp>
#include <wmoge/cooking/package_writer.hpp>
#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/ddc/cooked_file.hpp>
#include <wmoge/di/core_services.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/jobs/job_system.hpp>
#include <wmoge/mesh_tools/mesh_compiler.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/render/effects_source.generated.hpp>
#include <wmoge/render/light_probes_source.generated.hpp>
#include <wmoge/render/material_source.generated.hpp>
#include <wmoge/render/pipeline_warmup.hpp>
#include <wmoge/render/render_services.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/render/screen_effect_source.generated.hpp>
#include <wmoge/render/texture_source.generated.hpp>
#include <wmoge/rhi/null_device.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/texture_tools/texture_compiler.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>

namespace wmoge::render::test {
    namespace {

        using Bytes = std::vector<byte>;

        class TextSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override { text.append(message.text).push_back('\n'); }

            std::string text;
        };

        [[nodiscard]] asset::AssetId make_id(u8 value) {
            Uuid id;
            id.bytes[0]  = value;
            id.bytes[15] = 1;
            return asset::AssetId(id);
        }

        /** @brief Loads cooked meshes and textures from a package onto a device without a GPU. */
        class AssetLoadingTest : public ::testing::Test {
        protected:
            static constexpr u8 TEXTURE  = 1;
            static constexpr u8 MESH     = 2;
            static constexpr u8 OTHER    = 3;
            static constexpr u8 MATERIAL = 4;
            static constexpr u8 INSTANCE = 5;
            static constexpr u8 DECAL    = 6;
            static constexpr u8 FLARE    = 7;

            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                char       buffer[1'024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder.is_ok());
                const std::string path = std::string(folder.value()) + "/wmoge_render_asset_tests_data/"
                                         + ::testing::UnitTest::GetInstance()->current_test_info()->name();
                ASSERT_TRUE(m_files.initialize({.max_files = 16}));
                ASSERT_TRUE(m_files.add_root(
                    {.name = "test", .folder = path, .access = io::RootAccess::ReadWrite, .create_if_missing = true}
                ));
                ASSERT_TRUE(m_async_io->initialize({}));
                ASSERT_TRUE(m_jobs->initialize({.background_worker_count = 2u}));
                ASSERT_TRUE(schema::register_render(m_types));
            }

            void TearDown() override {
                m_assets.reset();
                m_source.reset();
                if (m_scene != nullptr) {
                    m_graph.reset();
                    m_system->shutdown();
                }

                m_lifecycle.shutdown();
                m_container.reset();
                m_registry.reset();
                m_jobs.reset();
                m_async_io.reset();
                m_files.shutdown();
                log::shutdown();
                m_entries.clear();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            [[nodiscard]] static texture_tools::CompiledTexture make_texture() {
                texture_tools::Image image{.width = 1024, .height = 512};
                image.pixels.assign(1024 * 512, {0.5f, 0.5f, 0.5f, 1.0f});
                texture_tools::CompiledTexture texture;
                std::string                    error;
                EXPECT_TRUE(compile_texture(image, {.use = TextureUse::Mask, .uncompressed = true}, texture, error))
                    << error;
                return texture;
            }

            /** @brief Return a square of two meters with three LODs, each with four times the triangles of the next. */
            [[nodiscard]] static mesh_tools::CompiledMesh make_mesh() {
                std::string text;
                u32         first = 1;
                for (u32 lod = 0; lod < 3; ++lod) {
                    const u32 size = 64u >> lod;
                    text += "o square_LOD" + std::to_string(lod) + "\n";
                    for (u32 i = 0; i < (size + 1) * (size + 1); ++i) {
                        const f32         x  = static_cast<f32>(i % (size + 1)) / static_cast<f32>(size);
                        const f32         y  = static_cast<f32>(i / (size + 1)) / static_cast<f32>(size);
                        const std::string uv = std::to_string(x) + " " + std::to_string(y);
                        text += "v " + std::to_string(x * 2.0f - 1.0f) + " " + std::to_string(y * 2.0f - 1.0f)
                                + " 0\nvt " + uv + "\n";
                    }

                    const auto corner = [&](u32 x, u32 y) {
                        const std::string index = std::to_string(first + y * (size + 1) + x);
                        return " " + index + "/" + index;
                    };
                    for (u32 i = 0; i < size * size; ++i) {
                        const u32 x = i % size;
                        const u32 y = i / size;
                        text += "f" + corner(x, y) + corner(x + 1, y) + corner(x + 1, y + 1) + corner(x, y + 1) + "\n";
                    }

                    first += (size + 1) * (size + 1);
                }

                mesh_tools::MeshFile     file;
                mesh_tools::CompiledMesh mesh;
                std::string              error;
                EXPECT_TRUE(file.read(std::as_bytes(Span<const char>(text)), "obj", error)) << error;
                EXPECT_TRUE(file.compile("square", {}, mesh, error)) << error;
                return mesh;
            }

            template<typename Source>
            void add(u8 id, Source description, std::vector<Bytes> parts) {
                ddc::AssetContent                content{.id = make_id(id), .parts = std::move(parts)};
                const reflection::ObjectView     view(description);
                serialization_tools::Diagnostics diagnostics;
                content.type = std::string(view.type().name);
                ASSERT_TRUE(serialization_tools::cook_object(view, {}, content.description, diagnostics))
                    << diagnostics.to_string();
                for (const reflection::AssetRef& reference : reflection::collect_asset_refs(view)) {
                    content.dependencies.push_back({.id = asset::AssetId(reference.id), .type = reference.type});
                }

                Bytes file;
                ASSERT_TRUE(ddc::build_cooked_file(content, file));
                ddc::CookedEntry& entry = m_entries.emplace_back();
                entry.path              = "test:/" + std::to_string(id) + ".wgcooked";
                ASSERT_TRUE(m_files.write_file(entry.path, file, io::Durability::Rebuildable));
                ASSERT_TRUE(entry.table.read(m_files, entry.path));
            }

            /** @brief Write the package and start everything. */
            void open(RendererSettings settings = {}, u64 memory_budget = 0) {
                serialization_tools::Diagnostics diagnostics;
                ASSERT_TRUE(cooking::write_package(m_files, m_entries, {}, "test:/", "game", diagnostics))
                    << diagnostics.to_string();

                settings.max_instances     = 1024;
                settings.max_visible_draws = 1024;
                settings.max_draw_groups   = 64;
                settings.packet_memory_mb  = 1;
                RenderSystemDesc desc;
                desc.settings = settings;
                ASSERT_TRUE(m_registry->initialize({}));
                m_registry->bind<Allocator>().to_instance(m_allocator);
                rhi::register_null_device(*m_registry, {});
                rhi::register_uploader(*m_registry, {.staging_size = 8 * 1024 * 1024});
                register_services(*m_registry, desc);
                m_registry->require<rhi::Device>();
                m_registry->require<rhi::Uploader>();
                m_registry->require<RenderSystem>();
                ASSERT_TRUE(m_container->construct(*m_registry));
                ASSERT_TRUE(m_lifecycle.initialize(*m_registry, *m_container));
                m_device   = &m_container->get<rhi::Device>();
                m_uploader = &m_container->get<rhi::Uploader>();
                m_system   = &m_container->get<RenderSystem>();
                m_graph    = std::make_unique<rdg::RenderGraph>(m_allocator, *m_device);
                ASSERT_TRUE(m_graph->initialize());
                m_scene_handle = m_system->create_scene().value();
                m_scene        = &m_system->get_scene(m_scene_handle);

                ASSERT_TRUE(m_system->add_loaders(m_loaders));
                m_source = std::make_unique<asset::PackageSource>(m_files);
                ASSERT_TRUE(m_source->open("test:/game.wgmanifest"));
                start_assets(memory_budget);
            }

            void start_assets(u64 memory_budget = 0) {
                m_assets = std::make_unique<asset::AssetSystem>(*m_async_io, m_files, *m_jobs, m_types, m_loaders);
                ASSERT_TRUE(m_assets->initialize({.source = m_source.get(), .memory_budget = memory_budget}));
            }

            void run_frame() {
                m_assets->update();
                if (m_is_streaming) {
                    m_system->update_streaming({m_scene_handle, m_camera, 1080});
                    m_system->apply_streaming(*m_assets);
                }

                m_scene->swap_packets();
                ASSERT_TRUE(m_device->begin_frame());
                rhi::CommandBuffer* const commands = &m_device->acquire_command_buffer(rhi::QueueType::Graphics, 0);
                m_uploader->publish(*commands);
                commands->close();
                ASSERT_TRUE(m_device->submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}));
                m_graph->begin();
                ASSERT_TRUE(m_system->begin_frame(*m_graph));
                ASSERT_TRUE(m_scene->apply(m_scene->get_read_packet(), *m_graph));
                ASSERT_TRUE(m_graph->compile());
                m_graph->record_all(0);
                ASSERT_TRUE(m_graph->submit());
                ASSERT_TRUE(m_uploader->flush(0));
                m_device->end_frame();
            }

            template<typename Condition>
            [[nodiscard]] bool run_until(Condition condition) {
                const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
                while (!condition()) {
                    if (std::chrono::steady_clock::now() > end || ::testing::Test::HasFatalFailure()) {
                        return false;
                    }

                    run_frame();
                    std::this_thread::sleep_for(std::chrono::microseconds(200));
                }

                return true;
            }

            void run_frames(u32 count) {
                for (u32 i = 0; i < count; ++i) {
                    run_frame();
                }
            }

            [[nodiscard]] asset::AssetIndex find(u8 id) const { return m_assets->find(make_id(id)); }
            [[nodiscard]] u32 get_level(u8 id) const { return m_assets->get_loaded_level(find(id)); }

            [[nodiscard]] bool load(asset::AssetGroup& group, std::initializer_list<u8> ids) {
                for (const u8 id : ids) {
                    EXPECT_TRUE(group.add(find(id)));
                }

                EXPECT_TRUE(group.request());
                return run_until([&] { return group.get_state() != asset::AssetState::Loading; })
                       && group.get_state() == asset::AssetState::Ready;
            }

            [[nodiscard]] bool has_message(StringView text) {
                log::flush();
                return m_sink.text.find(std::string_view(text.data(), text.size())) != std::string::npos;
            }

            SystemAllocator                       m_allocator;
            TextSink                              m_sink;
            u64                                   m_sequence = 0;
            io::FileSystem                        m_files;
            std::unique_ptr<io::AsyncIo>          m_async_io = std::make_unique<io::AsyncIo>(m_files);
            std::unique_ptr<jobs::JobSystem>      m_jobs     = std::make_unique<jobs::JobSystem>();
            const schema::Type*                   m_type_storage[64]{};
            schema::TypeRegistry                  m_types{m_type_storage};
            asset::LoaderRegistry                 m_loaders;
            std::vector<ddc::CookedEntry>         m_entries;
            std::unique_ptr<di::ServiceRegistry>  m_registry  = std::make_unique<di::ServiceRegistry>(m_allocator);
            std::unique_ptr<di::ServiceContainer> m_container = std::make_unique<di::ServiceContainer>(m_allocator);
            di::ServiceLifecycle                  m_lifecycle{m_allocator};
            std::unique_ptr<asset::PackageSource> m_source;
            std::unique_ptr<asset::AssetSystem>   m_assets;
            std::unique_ptr<rdg::RenderGraph>     m_graph;
            rhi::Device*                          m_device   = nullptr;
            rhi::Uploader*                        m_uploader = nullptr;
            RenderSystem*                         m_system   = nullptr;
            SceneHandle                           m_scene_handle;
            RenderScene*                          m_scene        = nullptr;
            bool                                  m_is_streaming = false;
            Camera                                m_camera{.world_from_camera = make_translation({0.0f, 0.0f, 5.0f})};
        };

        TEST_F(AssetLoadingTest, LoadsDecalsAndLensFlares) {
            const texture_tools::CompiledTexture texture = make_texture();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            DecalSource decal;
            decal.color = schema::AssetRefSource<Texture>(make_id(TEXTURE).uuid());
            decal.tint  = {0.5f, 0.25f, 0.125f, 1.0f};
            add(DECAL, decal, {});
            LensFlareSource flare;
            flare.elements.resize(3);
            flare.elements[1].size = 0.7f;
            add(FLARE, flare, {});
            flare.elements.resize(17);
            add(OTHER, flare, {});
            open();
            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {DECAL, FLARE}));

            // Their textures load larger mips as soon as the camera sees them.
            m_is_streaming       = true;
            PacketWriter& writer = m_scene->get_write_packet().get_writer();
            ASSERT_TRUE(writer.add_decal({
                .decal     = m_assets->get_handle<Decal>(find(DECAL)),
                .transform = math::to_affine({.scale = {4.0f, 4.0f, 1.0f}}),
            }));
            ASSERT_TRUE(run_until([&] { return get_level(TEXTURE) > 0; }));

            asset::AssetGroup broken(*m_assets);
            EXPECT_FALSE(load(broken, {OTHER}));
            EXPECT_TRUE(has_message("more than 16 elements"));
        }

        TEST_F(AssetLoadingTest, LoadsLightProbes) {
            LightProbesSource probes;
            probes.counts    = {5, 4, 2};
            probes.groups    = {1, 3, 7};
            const usize size = 5 * 4 * 2 * 3 * 3 * 8;
            add(OTHER, probes, {Bytes(size)});
            add(MESH, probes, {Bytes(size - 8)});
            probes.groups = {3, 1, 7};
            add(DECAL, probes, {Bytes(size)});
            RendererSettings settings;
            settings.max_probes        = 64;
            settings.max_probe_volumes = 4;
            open(settings);
            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {OTHER}));

            const ProbeVolumeDesc desc{.probes = m_assets->get_handle<LightProbes>(find(OTHER))};
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().add_probe_volume(desc));
            ASSERT_TRUE(run_until([&] { return m_scene->get_stats().updated_volume_count == 1; }));
            EXPECT_EQ(m_scene->get_stats().probe_volume_count, 1u);
            run_frame();
            EXPECT_EQ(m_scene->get_stats().updated_volume_count, 0u);

            // The texture has room for 64 probes, and one volume needs 40 of them.
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().add_probe_volume(desc));
            run_frames(2);
            EXPECT_TRUE(has_message("No space for a volume with 5 x 4 x 2 light probes"));
            EXPECT_EQ(m_scene->get_stats().updated_volume_count, 0u);

            for (const u8 id : {MESH, DECAL}) {
                asset::AssetGroup broken(*m_assets);
                EXPECT_FALSE(load(broken, {id})) << u32{id};
            }
        }

        TEST_F(AssetLoadingTest, LoadsScreenEffects) {
            std::ifstream     file(WG_TEST_SHADERS, std::ios::binary);
            const std::string library(std::istreambuf_iterator<char>(file), {});
            if (library.empty()) {
                GTEST_SKIP() << "No engine shaders";
            }

            const texture_tools::CompiledTexture texture = make_texture();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            ScreenEffectSource effect;
            effect.parameters = {{"amount", {0.5f}}};
            effect.textures   = {{.name = "dirt", .texture = schema::AssetRefSource<Texture>(make_id(TEXTURE).uuid())}};
            const auto  bytes = std::as_bytes(Span<const char>(library));
            const Bytes part(bytes.begin(), bytes.end());
            add(MATERIAL, effect, {part});
            effect.parameters.assign(17, {"many", {1.0f, 2.0f, 3.0f, 4.0f}});
            add(OTHER, effect, {part});
            open();
            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {MATERIAL}));
            EXPECT_TRUE(m_assets->get_handle<ScreenEffect>(find(MATERIAL)));

            // Its texture covers the whole image.
            m_is_streaming = true;
            ASSERT_TRUE(run_until([&] { return get_level(TEXTURE) > 0; }));
            asset::AssetGroup broken(*m_assets);
            EXPECT_FALSE(load(broken, {OTHER})) << "Too many numbers";
        }

        TEST_F(AssetLoadingTest, CreatesAllPipelinesInAdvance) {
            std::ifstream     file(WG_TEST_SHADERS, std::ios::binary);
            const std::string library(std::istreambuf_iterator<char>(file), {});
            if (library.empty()) {
                GTEST_SKIP() << "No engine shaders";
            }

            // More effects than one batch, and a broken one among them.
            constexpr u8                         FIRST   = 20;
            constexpr u32                        COUNT   = 70;
            const auto                           bytes   = std::as_bytes(Span<const char>(library));
            const texture_tools::CompiledTexture texture = make_texture();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            ScreenEffectSource effect;
            effect.textures = {{.name = "dirt", .texture = schema::AssetRefSource<Texture>(make_id(TEXTURE).uuid())}};
            for (u32 i = 0; i < COUNT; ++i) {
                effect.parameters.assign(i == 40 ? 17 : 1, {"many", {1.0f, 2.0f, 3.0f, 4.0f}});
                add(static_cast<u8>(FIRST + i), effect, {Bytes(bytes.begin(), bytes.end())});
            }

            open();
            EXPECT_EQ(m_assets->get_asset_count(), COUNT + 1);
            PipelineWarmup warmup(*m_assets);
            EXPECT_EQ(warmup.get_total_count(), COUNT) << "Textures have no pipelines";
            u32 finished = 0;
            u32 loaded   = 0;
            ASSERT_TRUE(run_until([&] {
                warmup.update();
                EXPECT_GE(warmup.get_finished_count(), finished);
                finished = warmup.get_finished_count();
                loaded   = std::max(loaded, m_assets->get_stats().loaded_count);
                return warmup.is_done();
            }));
            EXPECT_EQ(finished, COUNT);
            EXPECT_GT(loaded, 0u);
            EXPECT_LT(loaded, COUNT) << "Earlier ones make room";
            EXPECT_EQ(m_assets->get_stats().loaded_count, 0u);
            EXPECT_TRUE(has_message("No pipelines in advance"));

            const RenderSystemDesc desc;
            const Fingerprint      key = get_pipeline_key(*m_source, desc);
            EXPECT_EQ(get_pipeline_key(*m_source, desc), key);
            EXPECT_NE(get_pipeline_key(*m_source, {.passes = MaterialPass::GBuffer}), key);
            EXPECT_NE(get_pipeline_key(*m_source, {.shaders = bytes}), key);
        }

        TEST_F(AssetLoadingTest, ChangesLevelsOfTextures) {
            const texture_tools::CompiledTexture texture = make_texture();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            add(OTHER, TextureSource(texture.desc), texture.parts);
            open({}, 3'500'000);
            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {TEXTURE, OTHER}));
            EXPECT_EQ(m_assets->get_level_count(find(TEXTURE)), 4u);
            EXPECT_EQ(get_level(TEXTURE), 0u);
            const u64 base_size = m_assets->get_stats().memory_size;

            m_assets->set_wanted_level(find(TEXTURE), 4);
            ASSERT_TRUE(run_until([&] { return get_level(TEXTURE) == 4; }));
            EXPECT_GT(m_assets->get_stats().memory_size, base_size + 1024 * 512 * 4);
            EXPECT_EQ(m_system->get_stats().changing_textures, 0u);

            // Unneeded levels stay until something else needs the memory.
            m_assets->set_wanted_level(find(TEXTURE), 1);
            run_frames(10);
            EXPECT_EQ(get_level(TEXTURE), 4u);
            m_assets->set_wanted_level(find(OTHER), 4);
            ASSERT_TRUE(run_until([&] { return get_level(OTHER) == 4; }));
            EXPECT_EQ(get_level(TEXTURE), 1u);

            // A smaller texture can grow again.
            m_assets->set_wanted_level(find(TEXTURE), 2);
            ASSERT_TRUE(run_until([&] { return get_level(TEXTURE) == 2; }));
        }

        TEST_F(AssetLoadingTest, LoadsMaterialsWithTheirInstances) {
            std::ifstream     file(WG_TEST_SHADERS, std::ios::binary);
            const std::string library(std::istreambuf_iterator<char>(file), {});
            if (library.empty()) {
                GTEST_SKIP() << "No engine shaders";
            }

            const texture_tools::CompiledTexture texture = make_texture();
            const mesh_tools::CompiledMesh       mesh    = make_mesh();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            add(MESH, mesh.desc, mesh.parts);
            MaterialSource material;
            material.parameters = {{"gloss", {0.5f}}, {"tint", {1.0f, 1.0f, 1.0f}}};
            material.textures   = {{.name = "albedo"}};
            const auto bytes    = std::as_bytes(Span<const char>(library));
            add(MATERIAL, material, {Bytes(bytes.begin(), bytes.end())});
            MaterialInstanceSource instance;
            instance.parent     = schema::AssetRefSource<Material>(make_id(MATERIAL).uuid());
            instance.parameters = {{"tint", {1.0f, 0.0f, 0.0f}}};
            instance.textures   = {
                {.name = "albedo", .texture = schema::AssetRefSource<Texture>(make_id(TEXTURE).uuid())}
            };
            add(INSTANCE, instance, {});
            open();

            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {INSTANCE, MESH}));
            EXPECT_EQ(m_system->get_stats().material_count, 1u);
            EXPECT_EQ(m_system->get_stats().material_instance_count, 1u);
            const auto loaded = m_assets->get_handle<MaterialInstance>(find(INSTANCE));
            const auto parent = m_assets->get_handle<Material>(find(MATERIAL));

            // Code can add instances of a loaded material.
            const MaterialOverrides::Parameter known[]   = {{.name = "gloss"_sid, .value = {1.0f, 0.0f, 0.0f, 0.0f}}};
            const MaterialOverrides::Parameter unknown[] = {{.name = "size"_sid, .value = {}}};
            const auto created = m_system->create_material_instance(parent, {.parameters = known, .textures = {}});
            ASSERT_TRUE(created.is_ok());
            EXPECT_EQ(
                m_system->create_material_instance(parent, {.parameters = unknown, .textures = {}}).status(),
                StatusCode::NotFound
            );
            EXPECT_EQ(m_system->get_stats().material_instance_count, 2u);

            run_frame();
            EXPECT_EQ(m_scene->get_stats().uploaded_bytes, 0u);
            PacketWriter* writer = &m_scene->get_write_packet().get_writer();
            const auto    object = writer->add_instance({
                .mesh      = m_assets->get_handle<Mesh>(find(MESH)),
                .materials = {&loaded, 1},
            });
            ASSERT_TRUE(object.is_ok());
            run_frame();
            writer = &m_scene->get_write_packet().get_writer();
            ASSERT_TRUE(writer->set_material_parameter(loaded, "tint"_sid, {0.0f, 1.0f, 0.0f, 0.0f}));
            ASSERT_TRUE(writer->set_material_texture(created.value(), "albedo"_sid, {}));
            run_frame();
            EXPECT_GE(m_scene->get_stats().uploaded_bytes, 2u * 320u);
            EXPECT_FALSE(has_message("unknown material parameter"));
            writer = &m_scene->get_write_packet().get_writer();
            ASSERT_TRUE(writer->set_material_parameter(loaded, "size"_sid, {}));
            m_system->destroy_material_instance(created.value());
            ASSERT_TRUE(writer->set_material_parameter(created.value(), "gloss"_sid, {}));
            run_frame();
            EXPECT_TRUE(has_message("unknown material parameter"));

            // A removed object no longer needs its material.
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().remove_instance(object.value()));
            run_frames(3);
            group.release();
            run_frames(3);
            m_assets->shutdown();
            EXPECT_EQ(m_system->get_stats().material_count, 0u);
            EXPECT_EQ(m_system->get_stats().material_instance_count, 0u);
        }

        TEST_F(AssetLoadingTest, RejectsDamagedMaterials) {
            MaterialSource material;
            add(MATERIAL, material, {Bytes(4096)});
            open();
            asset::AssetGroup group(*m_assets);
            EXPECT_FALSE(load(group, {MATERIAL}));
            EXPECT_EQ(group.get_state(), asset::AssetState::Failed);
        }

        TEST_F(AssetLoadingTest, StopsLoadingAtAnyTime) {
            const texture_tools::CompiledTexture texture = make_texture();
            const mesh_tools::CompiledMesh       mesh    = make_mesh();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            add(MESH, mesh.desc, mesh.parts);
            open();
            for (u32 frames = 0; frames < 24; ++frames) {
                {
                    asset::AssetGroup group(*m_assets);
                    EXPECT_TRUE(group.add(find(TEXTURE)));
                    EXPECT_TRUE(group.add(find(MESH)));
                    EXPECT_TRUE(group.request());
                    m_assets->set_wanted_level(find(TEXTURE), 4);
                    m_assets->set_wanted_level(find(MESH), 2);
                    run_frames(frames);
                    m_assets->set_wanted_level(find(TEXTURE), 1);
                    m_assets->set_wanted_level(find(MESH), 1);
                    run_frames(frames % 5);
                }

                // The system unloads everything when it ends, also what is still on its way.
                m_assets.reset();
                start_assets();
                ASSERT_TRUE(run_until([&] {
                    const RenderSystemStats stats = m_system->get_stats();
                    return stats.texture_count == 0 && stats.mesh_count == 0 && stats.changing_textures == 0;
                })) << frames;
            }

            EXPECT_EQ(m_system->get_stats().waiting_bytes, 0u);
        }

        TEST_F(AssetLoadingTest, LoadsDetailWhenTheCameraIsNear) {
            const texture_tools::CompiledTexture texture = make_texture();
            const mesh_tools::CompiledMesh       mesh    = make_mesh();
            add(TEXTURE, TextureSource(texture.desc), texture.parts);
            add(MESH, mesh.desc, mesh.parts);
            open();
            asset::AssetGroup group(*m_assets);
            ASSERT_TRUE(load(group, {TEXTURE, MESH}));
            const Handle<Material>         material = m_system->create_engine_material({}).value();
            const Handle<MaterialInstance> instance =
                m_system
                    ->create_engine_instance(
                        material,
                        {.base_color_texture = m_assets->get_handle<Texture>(find(TEXTURE))}
                    )
                    .value();
            const InstanceHandle object = m_scene->get_write_packet()
                                              .get_writer(0)
                                              .add_instance({
                                                  .mesh      = m_assets->get_handle<Mesh>(find(MESH)),
                                                  .materials = {&instance, 1},
                                              })
                                              .value();

            m_is_streaming             = true;
            m_camera.world_from_camera = make_translation({0.0f, 0.0f, 300.0f});
            run_frames(30);
            EXPECT_EQ(get_level(MESH), 0u);
            EXPECT_EQ(get_level(TEXTURE), 0u);

            m_camera.world_from_camera = make_translation({0.0f, 0.0f, 2.0f});
            ASSERT_TRUE(run_until([&] { return get_level(MESH) == 2 && get_level(TEXTURE) == 4; }));

            m_is_streaming = false;
            ASSERT_TRUE(m_scene->get_write_packet().get_writer(0).remove_instance(object));
            run_frames(2);
            m_system->destroy_material_instance(instance);
            m_system->destroy_material(material);
        }

        TEST_F(AssetLoadingTest, KeepsCoarseLodsWhenMemoryIsFull) {
            // All coarse and middle LODs fit into the memory, but only one of the finest.
            constexpr u8                   COUNT = 10;
            const mesh_tools::CompiledMesh mesh  = make_mesh();
            for (u8 id = 1; id <= COUNT; ++id) {
                add(id, mesh.desc, mesh.parts);
            }

            open({.geometry_memory_mb = 1});
            asset::AssetGroup group(*m_assets);
            for (u8 id = 1; id <= COUNT; ++id) {
                ASSERT_TRUE(group.add(find(id)));
            }

            ASSERT_TRUE(load(group, {}));
            for (u8 id = 1; id <= COUNT; ++id) {
                m_assets->set_wanted_level(find(id), 2);
            }

            const auto find_finest = [&](u8 ignored) {
                for (u8 id = 1; id <= COUNT; ++id) {
                    if (id != ignored && get_level(id) == 2) {
                        return id;
                    }
                }

                return u8{0};
            };
            ASSERT_TRUE(run_until([&] { return find_finest(0) != 0; }));
            const u8 first = find_finest(0);
            run_frames(100);
            EXPECT_EQ(find_finest(first), 0u);
            EXPECT_EQ(group.get_state(), asset::AssetState::Ready);

            // Detail that nobody needs makes room for another mesh.
            m_assets->set_wanted_level(find(first), 0);
            ASSERT_TRUE(run_until([&] { return find_finest(first) != 0; }));
            EXPECT_EQ(get_level(first), 0u);
        }

        TEST_F(AssetLoadingTest, RejectsDamagedParts) {
            texture_tools::CompiledTexture texture = make_texture();
            texture.parts[0].pop_back();
            add(1, TextureSource(texture.desc), texture.parts);

            mesh_tools::CompiledMesh mesh = make_mesh();
            add(2, mesh.desc, {Bytes(mesh.parts[0].size(), byte{0xFF})});
            mesh.desc.lods[2].submeshes[0].slot = 5;
            add(3, mesh.desc, mesh.parts);
            open();
            for (u8 id = 1; id <= 3; ++id) {
                asset::AssetGroup group(*m_assets);
                EXPECT_FALSE(load(group, {id}));
                EXPECT_EQ(group.get_state(), asset::AssetState::Failed) << u32{id};
            }
        }

    } // namespace
} // namespace wmoge::render::test
