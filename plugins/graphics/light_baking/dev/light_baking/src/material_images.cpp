// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "gpu_commands_internal.hpp"
#include "material_images_internal.hpp"

#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/uploader.hpp>
#include <wmoge/schema/schema.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>

namespace wmoge::light_baking::detail {

    namespace {

        constexpr u32 MAX_FRAMES = 10'000; ///< Until all textures must have arrived on the GPU.

        /** @brief Cooked materials and textures with the objects made from them. */
        class MaterialSet {
        public:
            explicit MaterialSet(cooking::CookContext& context)
                : m_context(context) {}

            /** @brief Select the system that gets the objects. The set has to outlive it. */
            void set_system(render::RenderSystem& system) noexcept { m_system = &system; }

            /** @brief Read an asset with everything it refers to. */
            [[nodiscard]] bool read(asset::AssetId id) {
                if (m_assets.contains(id)) {
                    return true;
                }

                Entry& entry = m_assets[id];
                if (!m_context.read_asset(id, entry.pieces)) {
                    return false;
                }

                const std::vector<byte>& description = entry.pieces.front();
                std::memcpy(&entry.header, description.data(), sizeof(entry.header));
                entry.references.resize(entry.header.asset_count);
                if (!entry.references.empty()) {
                    const usize size = entry.references.size() * sizeof(schema::AssetRecord);
                    std::memcpy(entry.references.data(), description.data() + sizeof(entry.header), size);
                }

                return std::ranges::all_of(entry.references, [this](const schema::AssetRecord& record) {
                    return read(asset::AssetId(record.id));
                });
            }

            [[nodiscard]] u32 get_count() const noexcept { return static_cast<u32>(m_assets.size()); }

            [[nodiscard]] Result<Handle<render::MaterialInstance>>
            create_instance(asset::AssetId id, BakedMaterial& out_material) {
                Entry&     entry = m_assets.at(id);
                const auto desc  = open<render::MaterialInstanceDesc>(entry);
                WG_TRY(desc.status());
                const auto instance = m_system->create_material_instance(*desc.value());
                WG_TRY(instance.status());

                // The parent is open now, because the instance refers to it.
                for (const schema::AssetRecord& record : entry.references) {
                    if (const render::MaterialDesc* const material = m_assets.at(asset::AssetId(record.id)).material) {
                        out_material.blocks_light = material->blend == render::BlendMode::Opaque
                                                    || material->blend == render::BlendMode::Cutout;
                        out_material.two_sided    = material->two_sided;
                    }
                }

                return instance;
            }

        private:
            struct Entry {
                std::vector<std::vector<byte>>   pieces{};
                schema::BlockHeader              header{};
                std::vector<schema::AssetRecord> references{};
                const render::MaterialDesc*      material = nullptr;
                u64                              handle   = 0; ///< Zero until the object exists.
            };

            /** @brief Open a description after creating the objects that it refers to. Possible only once. */
            template<typename Desc>
            [[nodiscard]] Result<const Desc*> open(Entry& entry) {
                std::vector<u64> handles;
                for (const schema::AssetRecord& record : entry.references) {
                    const Result<u64> handle = get_handle(asset::AssetId(record.id));
                    WG_TRY(handle.status());
                    handles.push_back(handle.value());
                }

                return schema::open_block<Desc>(entry.pieces.front(), {.assets = handles, .entities = {}});
            }

            [[nodiscard]] Result<u64> get_handle(asset::AssetId id) {
                Entry& entry = m_assets.at(id);
                if (!entry.handle) {
                    const bool        is_texture = entry.header.type == schema::AssetTraits<render::Texture>::TYPE;
                    const Result<u64> handle     = is_texture ? create_texture(entry) : create_material(entry);
                    WG_TRY(handle.status());
                    entry.handle = handle.value();
                }

                return entry.handle;
            }

            [[nodiscard]] Result<u64> create_texture(Entry& entry) {
                const auto desc = open<render::TextureDesc>(entry);
                WG_TRY(desc.status());

                // The mips in the base part are as large as a tile.
                render::TextureDesc small = *desc.value();
                small.width               = std::max(small.width >> small.base_mip, 1u);
                small.height              = std::max(small.height >> small.base_mip, 1u);
                small.depth               = std::max(small.depth >> small.base_mip, 1u);
                small.mips -= small.base_mip;
                small.base_mip     = 0;
                const auto texture = m_system->create_texture({.desc = small, .mips = entry.pieces.at(1)});
                WG_TRY(texture.status());
                return asset::to_raw_handle(texture.value()).bits;
            }

            [[nodiscard]] Result<u64> create_material(Entry& entry) {
                const auto desc = open<render::MaterialDesc>(entry);
                WG_TRY(desc.status());
                const auto material = m_system->create_material(*desc.value(), entry.pieces.at(1));
                WG_TRY(material.status());
                entry.material = desc.value();
                return asset::to_raw_handle(material.value()).bits;
            }

        private:
            cooking::CookContext&           m_context;
            render::RenderSystem*           m_system = nullptr;
            std::map<asset::AssetId, Entry> m_assets; ///< Descriptions have to outlive the materials.
        };

        /** @brief Square of one meter that faces along Z. */
        [[nodiscard]] Result<Handle<render::Mesh>> create_square(render::RenderSystem& system) {
            constexpr Vec2       CORNERS[]{{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
            constexpr u32        INDICES[]{0, 1, 2, 0, 2, 3};
            Vec3                 positions[4];
            render::PackedVertex vertices[4];
            for (usize i = 0; i < 4; ++i) {
                positions[i] = {CORNERS[i].x, CORNERS[i].y, 0.0f};
                vertices[i]  = {
                    .normal  = render::pack_normal({0.0f, 0.0f, 1.0f}),
                    .tangent = render::pack_tangent({1.0f, 0.0f, 0.0f, 1.0f}),
                    .uv      = {CORNERS[i].x + 0.5f, 0.5f - CORNERS[i].y},
                };
            }

            const render::SubmeshData submesh{.first_index = 0, .index_count = 6, .slot = 0};
            const render::MeshLodData lod{
                .positions  = positions,
                .attributes = std::as_bytes(Span<const render::PackedVertex>(vertices)),
                .indices    = INDICES,
                .submeshes  = {&submesh, 1},
            };
            return system.create_mesh({
                .bounds     = {.min = positions[0], .max = positions[2]},
                .slot_count = 1,
                .lods       = {&lod, 1},
            });
        }

        /** @brief Everything that draws one image and then goes away. */
        class Drawing {
        public:
            Drawing(rhi::Device& device, MaterialImages& images)
                : m_device(device),
                  m_images(images),
                  m_uploader(device),
                  m_system(m_allocator, device, m_uploader),
                  m_graph(m_allocator, device) {}

            ~Drawing() {
                static_cast<void>(m_device.wait_idle());
                m_graph.shutdown();
                m_system.shutdown();
                m_uploader.shutdown();
            }

            Drawing(const Drawing&)            = delete;
            Drawing& operator=(const Drawing&) = delete;

            [[nodiscard]] render::RenderSystem& get_system() noexcept { return m_system; }

            Status initialize(Span<const byte> shaders, u32 material_count, u32 asset_count) {
                WG_TRY(m_uploader.initialize({.staging_size = 64 * 1024 * 1024}));
                render::RenderSystemDesc desc{.settings = {}, .shaders = shaders};
                desc.passes                        = render::MaterialPass::Depth | render::MaterialPass::GBuffer;
                render::RendererSettings& settings = desc.settings;
                settings.max_instances             = material_count;
                settings.max_visible_draws         = material_count;
                settings.max_draw_groups           = material_count;
                settings.max_transparent_draws     = material_count;
                settings.max_meshes                = 4;
                settings.max_textures              = asset_count + 16;
                settings.max_materials             = asset_count + 16;
                settings.max_material_instances    = asset_count + 16;
                settings.shadow_atlas_size         = 1024;
                settings.geometry_memory_mb        = 1;
                settings.packet_memory_mb          = 4;
                WG_TRY(m_system.initialize(desc));
                WG_TRY(m_graph.initialize());

                const auto scene = m_system.create_scene();
                WG_TRY(scene.status());
                m_scene = scene.value();

                const u32  size     = m_images.get_width();
                const auto renderer = m_system.create_renderer({
                    .implementation = "baking"_sid,
                    .type           = render::ViewType::MaterialPreview,
                    .target         = {.width = size * 2, .height = size, .format = rhi::Format::Rgba16Float},
                });
                WG_TRY(renderer.status());
                m_renderer = renderer.value();

                const auto mesh = create_square(m_system);
                WG_TRY(mesh.status());
                m_mesh = mesh.value();

                const auto texture = m_device.create_texture({
                    .name   = "baked materials",
                    .format = rhi::Format::Rgba16Float,
                    .extent = {size * 2, size},
                    .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                });
                WG_TRY(texture.status());
                m_images.texture = texture.value();
                return StatusCode::Ok;
            }

            /** @brief Place a material on the tile with this index. */
            Status add(u32 tile, Handle<render::MaterialInstance> material) {
                const auto column = static_cast<f32>(tile % m_images.tiles_per_row);
                const auto row    = static_cast<f32>(tile / m_images.tiles_per_row);
                return get_scene()
                    .get_write_packet()
                    .get_writer()
                    .add_instance({
                        .mesh      = m_mesh,
                        .materials = {&material, 1},
                        .transform = {math::to_mat3(Quat()), Vec3(column + 0.5f, -row - 0.5f, 0.0f)},
                    })
                    .status();
            }

            /** @brief Wait for the textures, then draw the image. */
            Status draw() {
                for (u32 frame = 0; frame < MAX_FRAMES; ++frame) {
                    WG_TRY(run_frame(false));
                    const render::RenderSystemStats stats = m_system.get_stats();
                    if (stats.changing_textures == 0 && stats.waiting_bytes == 0
                        && get_scene().get_stats().waiting_count == 0) {
                        return run_frame(true);
                    }
                }

                return StatusCode::SystemError;
            }

        private:
            [[nodiscard]] render::RenderScene& get_scene() noexcept { return m_system.get_scene(m_scene); }

            Status run_frame(bool draws) {
                get_scene().swap_packets();
                WG_TRY(m_device.begin_frame());
                const Status status = build_frame(draws);
                m_device.end_frame();
                const Status idle = m_device.wait_idle();
                return status ? idle : status;
            }

            Status build_frame(bool draws) {
                rhi::CommandBuffer* commands = &m_device.acquire_command_buffer(rhi::QueueType::Graphics, 0);
                m_uploader.publish(*commands);
                commands->close();
                WG_TRY(
                    m_device.submit({.queue = rhi::QueueType::Graphics, .command_buffers = {&commands, 1}}).status()
                );
                m_graph.begin();
                WG_TRY(m_system.begin_frame(m_graph));
                WG_TRY(m_uploader.flush(0));
                WG_TRY(get_scene().apply(get_scene().get_read_packet(), m_graph));
                if (draws) {
                    WG_TRY(add_image());
                }

                WG_TRY(m_graph.compile());
                m_graph.record_all(0);
                return m_graph.submit().status();
            }

            Status add_image() {
                const rdg::TextureRef target = m_graph.import_texture(
                    "baked materials",
                    m_images.texture,
                    {
                        .before       = rhi::ResourceState::Undefined,
                        .after        = rhi::ResourceState::ShaderRead,
                        .after_stages = rhi::ShaderStage::Compute,
                    }
                );
                const auto                        rows = static_cast<f32>(m_images.tiles_per_row);
                const render::PostProcessSettings post_process;
                // The image of a flat surface does not depend on the distance of the camera.
                return m_system.get_renderer(m_renderer)
                    .render({
                        .graph  = m_graph,
                        .scene  = get_scene(),
                        .target = target,
                        .camera =
                            {
                                .world_from_camera = {math::to_mat3(Quat()), Vec3(rows * 0.5f, -rows * 0.5f, rows)},
                                .vertical_fov      = 2.0f * std::atan(0.5f),
                            },
                        .time         = {},
                        .post_process = post_process,
                        .camera_cut   = true,
                    });
            }

        private:
            rhi::Device&           m_device;
            MaterialImages&        m_images;
            SystemAllocator        m_allocator;
            rhi::Uploader          m_uploader;
            render::RenderSystem   m_system;
            rdg::RenderGraph       m_graph;
            render::SceneHandle    m_scene;
            render::RendererHandle m_renderer;
            Handle<render::Mesh>   m_mesh;
        };

    } // namespace

    bool draw_materials(
        rhi::Device&                       device,
        Span<const byte>                   shaders,
        const std::vector<asset::AssetId>& instances,
        cooking::CookContext&              context,
        MaterialImages&                    out_images
    ) {
        const auto count         = std::max(static_cast<u32>(instances.size()), 1u);
        out_images.tiles_per_row = static_cast<u32>(std::ceil(std::sqrt(static_cast<f32>(count))));
        out_images.materials.assign(instances.size(), {});
        if (out_images.get_width() * 2 > device.get_caps().max_texture_size_2d) {
            context.report(fmt::format("the scene uses {} materials, which is too much for baking", count));
            return false;
        }

        MaterialSet materials(context);
        Drawing     drawing(device, out_images);
        materials.set_system(drawing.get_system());
        for (const asset::AssetId id : instances) {
            if (!materials.read(id)) {
                return false;
            }
        }

        const auto draw = [&]() -> Status {
            WG_TRY(drawing.initialize(shaders, count, materials.get_count()));
            for (u32 i = 0; i < instances.size(); ++i) {
                const auto instance = materials.create_instance(instances[i], out_images.materials[i]);
                WG_TRY(instance.status());
                if (out_images.materials[i].blocks_light) {
                    WG_TRY(drawing.add(i, instance.value()));
                }
            }

            return drawing.draw();
        };
        if (const Status status = draw(); !status) {
            context.report(fmt::format("cannot draw the materials of the scene: {}", status));
            if (out_images.texture) {
                static_cast<void>(device.wait_idle());
                device.destroy(out_images.texture);
                out_images.texture = {};
            }

            return false;
        }

        return true;
    }

} // namespace wmoge::light_baking::detail
