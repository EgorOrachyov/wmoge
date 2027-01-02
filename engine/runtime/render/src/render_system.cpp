// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"
#include "pipelines_internal.hpp"
#include "renderers/renderer_baking_internal.hpp"
#include "renderers/renderer_deferred_internal.hpp"
#include "renderers/renderer_preview_internal.hpp"
#include "system_state_internal.hpp"

#include <wmoge/asset/loader_registry.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/depth_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/light_groups_cs.generated.hpp>
#include <wmoge/engine/shaders/scene_update_cs.generated.hpp>
#include <wmoge/engine/shaders/shadow_vs_ps.generated.hpp>
#include <wmoge/render/render_system.hpp>

#include <algorithm>
#include <iterator>

namespace wmoge::render {

    namespace {

        // Scenes and renderers reserve much memory, so there are only a few of them.
        constexpr u32 MAX_SCENES    = 16;
        constexpr u32 MAX_RENDERERS = 64;

        constexpr usize MIN_PACKET_PAGE = detail::PacketMemory::MIN_PAGE_SIZE;
        constexpr usize MAX_PACKET_PAGE = 4 * 1024 * 1024;

        [[nodiscard]] detail::MaterialValues to_material_values(const EngineMaterialValues& values) noexcept {
            detail::MaterialValues result;
            const f32              parameters[] = {
                values.base_color.r,
                values.base_color.g,
                values.base_color.b,
                values.base_color.a,
                values.emission.r,
                values.emission.g,
                values.emission.b,
                values.roughness,
                values.metallic,
                values.specular,
                values.normal_strength,
            };
            std::ranges::copy(parameters, result.gpu.parameters);
            result.gpu.parameters[detail::MaterialValues::CUTOUT_PARAMETER]   = values.cutout_value;
            result.gpu.parameters[detail::MaterialValues::SPARKLES_PARAMETER] = values.sparkles ? 1.0f : 0.0f;

            const auto get_texture = [&](Handle<Texture> texture, TextureUse use) {
                return detail::MaterialTexture{
                    .texture = texture,
                    .use     = use,
                    .filter  = values.filter,
                    .wrap    = values.wrap,
                };
            };
            result.textures[0] = get_texture(values.base_color_texture, TextureUse::Color);
            result.textures[1] = get_texture(values.normal_texture, TextureUse::Normal);
            result.textures[2] = get_texture(values.surface_texture, TextureUse::Mask);
            result.textures[3] = get_texture(values.emission_texture, TextureUse::Color);
            result.textures[detail::MaterialValues::CUTOUT_TEXTURE] = result.textures[0];
            return result;
        }

    } // namespace

    namespace detail {

        RenderSystemState::RenderSystemState(
            Allocator&              memory,
            rhi::Device&            gpu,
            rhi::Uploader&          uploader,
            const RenderSystemDesc& desc
        ) noexcept
            : allocator(memory),
              device(gpu),
              settings(desc.settings),
              live_settings(desc.live_settings != nullptr ? *desc.live_settings : settings),
              passes(desc.passes),
              pipeline_cache(gpu),
              geometry(memory, gpu),
              textures(memory, gpu, uploader),
              materials(memory, gpu),
              effects(memory),
              light_probes(memory, gpu, uploader),
              screen_effects(memory, gpu),
              mesh_loader(geometry),
              texture_loader(textures),
              material_loader(materials, desc.passes),
              instance_loader(materials),
              decal_loader(effects),
              lens_flare_loader(effects),
              screen_effect_loader(screen_effects),
              light_probes_loader(light_probes),
              streaming(*this),
#if WG_ENABLE_NON_RETAIL
              debug_ui_pass(*this),
#endif
              scenes(memory),
              renderers(memory) {
        }

        RenderSystemState::~RenderSystemState() {
            renderers.for_each([&](RendererHandle, RendererEntry& entry) {
                std::destroy_at(entry.renderer);
                allocator.deallocate(entry.renderer);
            });
            scenes.for_each([&](SceneHandle, SceneEntry*& entry) {
                std::destroy_at(entry);
                allocator.deallocate(entry);
            });
            light_probes.shutdown();
            screen_effects.shutdown();
            materials.shutdown();
            textures.shutdown();
            geometry.shutdown();
        }

        Status RenderSystemState::initialize(Span<const byte> shaders) noexcept {
            WG_TRY(scenes.try_reserve(MAX_SCENES, WG_ALLOC_META("render scenes")));
            WG_TRY(renderers.try_reserve(MAX_RENDERERS, WG_ALLOC_META("renderers")));

            // Blocks of changes fit into the smallest page, and all debug shapes into the largest one.
            const usize packet_memory = usize{settings.packet_memory_mb} * 1024 * 1024;
            const usize page_size     = std::clamp<usize>(packet_memory / 8, MIN_PACKET_PAGE, MAX_PACKET_PAGE);
            WG_TRY(packet_pages.initialize({.page_size = page_size, .max_pages = packet_memory / page_size}));
            WG_TRY(geometry.initialize(settings));
            WG_TRY(textures.initialize(settings));
            WG_TRY(materials.initialize(settings));
            WG_TRY(effects.initialize());
            WG_TRY(light_probes.initialize(settings));
            WG_TRY(screen_effects.initialize());
            if (shaders.empty() && device.get_caps().adapter_type == rhi::AdapterType::Null) {
                return StatusCode::Ok;
            }

            const auto library = shader::ShaderLibrary::open(shaders);
            if (!library) {
                WG_LOG_ERROR(LOG_RENDER, "Cannot open the engine shaders: {}", to_string(library.status().get_code()));
                return library.status();
            }

            m_library = library.value();
            pipeline_cache.set_library(*m_library);
            return create_pipelines();
        }

        Status RenderSystemState::create_pipelines() noexcept {
            namespace update_shader = shaders::scene_update_cs;
            namespace depth_shader  = shaders::depth_vs_ps;
            namespace shadow_shader = shaders::shadow_vs_ps;

            WG_TRY(pipeline_cache.get(update_shader::COPY_PASS, pipelines.upload.copy));
            WG_TRY(pipeline_cache.get(update_shader::TRANSFORMS_PASS, pipelines.upload.transforms));
            WG_TRY(pipeline_cache.get(shaders::light_groups_cs::ADD_PASS, pipelines.light_groups));
            constexpr StringView SIDES[] = {"one_sided", "two_sided", "mirrored"};
            for (usize i = 0; i < std::size(SIDES); ++i) {
                const PipelineUse use{.state = SIDES[i], .depth_format = DEPTH_FORMAT};
                WG_TRY(pipeline_cache.get(depth_shader::OPAQUE_PASS, use, pipelines.depth_opaque[i]));
                WG_TRY(pipeline_cache.get(depth_shader::CUTOUT_PASS, use, pipelines.depth_cutout[i]));
                WG_TRY(pipeline_cache.get(shadow_shader::OPAQUE_PASS, use, pipelines.shadow_opaque[i]));
                WG_TRY(pipeline_cache.get(shadow_shader::CUTOUT_PASS, use, pipelines.shadow_cutout[i]));
            }

            return StatusCode::Ok;
        }

    } // namespace detail

    Result<MaterialPasses> get_material_passes(Span<const StringView> renderers) noexcept {
        if (renderers.empty()) {
            return RenderSystemDesc().passes;
        }

        MaterialPasses passes;
        for (const StringView name : renderers) {
            if (name == "deferred") {
                passes |= RendererDeferred::PASSES;
            } else if (name == "preview") {
                passes |= RendererPreview::PASSES;
            } else {
                WG_LOG_ERROR(LOG_RENDER, "Unknown renderer '{}'", name);
                return StatusCode::NotFound;
            }
        }

        return passes;
    }

    u64 get_frame_data_size(const RendererSettings& settings) noexcept {
        // Rounded up sizes of what the passes write for each object.
        constexpr u64 TRANSFORM_SIZE  = sizeof(Affine3) + 2 * sizeof(u32); // Also removals.
        constexpr u64 DRAW_GROUP_SIZE = 64;
        constexpr u64 DRAW_SIZE       = 64;
        constexpr u64 DECAL_SIZE      = 192;
        constexpr u64 LIGHT_SIZE      = 192;
        constexpr u64 FLARE_SIZE      = 512;

        // Views, visible lights, constants and debug shapes do not depend on the settings.
        constexpr u64 FIXED_SIZE = 6 * 1024 * 1024;
        return FIXED_SIZE + u64{settings.upload_mb_per_frame} * 1024 * 1024 + settings.max_instances * TRANSFORM_SIZE
               + settings.max_draw_groups * DRAW_GROUP_SIZE + settings.max_transparent_draws * DRAW_SIZE
               + settings.max_visible_decals * DECAL_SIZE + settings.max_fake_lights * LIGHT_SIZE
               + settings.max_flares * FLARE_SIZE;
    }

    RenderSystem::RenderSystem(Allocator& allocator, rhi::Device& device, rhi::Uploader& uploader) noexcept
        : m_allocator(allocator),
          m_device(device),
          m_uploader(uploader) {}

    RenderSystem::~RenderSystem() {
        shutdown();
    }

    Status RenderSystem::initialize(const RenderSystemDesc& desc) noexcept {
        WG_VERIFY(m_state == nullptr, "Shut down the render system first");
        void* const storage = m_allocator.try_allocate(
            sizeof(detail::RenderSystemState),
            alignof(detail::RenderSystemState),
            WG_ALLOC_META("render system")
        );
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        m_state = std::construct_at(
            static_cast<detail::RenderSystemState*>(storage),
            m_allocator,
            m_device,
            m_uploader,
            desc
        );
        Status status = m_state->initialize(desc.shaders);
        if (status) {
            status = add_renderer_type("preview"_sid, &create_renderer_preview);
            status = status ? add_renderer_type("deferred"_sid, &create_renderer_deferred) : status;
#if WG_ENABLE_NON_RETAIL
            status = status ? add_renderer_type("baking"_sid, &create_renderer_baking) : status;
#endif
        }

        if (!status) {
            shutdown();
        }

        return status;
    }

    void RenderSystem::shutdown() noexcept {
        if (m_state != nullptr) {
            std::destroy_at(m_state);
            m_allocator.deallocate(m_state);
            m_state = nullptr;
        }
    }

    Status RenderSystem::begin_frame(rdg::RenderGraph& graph) noexcept {
        WG_PROFILE_FUNCTION();
        detail::RenderSystemState&     state  = *m_state;
        const u64                      budget = u64{state.settings.upload_mb_per_frame} * 1024 * 1024;
        const detail::UploadPipelines& upload = state.pipelines.upload;
        ++state.frame;
        state.upload_budget = state.geometry.update(graph, upload, budget, state.frame);
        state.textures.update(graph, state.frame);
        state.light_probes.update();
        state.uploaded_bytes = budget - state.upload_budget + state.materials.update(graph, upload, state.textures);
        return StatusCode::Ok;
    }

    Status RenderSystem::add_loaders(asset::LoaderRegistry& loaders) noexcept {
        WG_TRY(loaders.add<Mesh>(m_state->mesh_loader));
        WG_TRY(loaders.add<Texture>(m_state->texture_loader));
        WG_TRY(loaders.add<Material>(m_state->material_loader));
        WG_TRY(loaders.add<Decal>(m_state->decal_loader));
        WG_TRY(loaders.add<LensFlare>(m_state->lens_flare_loader));
        WG_TRY(loaders.add<ScreenEffect>(m_state->screen_effect_loader));
        WG_TRY(loaders.add<LightProbes>(m_state->light_probes_loader));
        return loaders.add<MaterialInstance>(m_state->instance_loader);
    }

    void RenderSystem::update_streaming(const StreamingView& view) noexcept {
        m_state->streaming.update(get_scene(view.scene).get_state(), view);
    }

    void RenderSystem::apply_streaming(asset::AssetSystem& assets) noexcept {
        m_state->streaming.apply(assets);
    }

    Result<SceneHandle> RenderSystem::create_scene() noexcept {
        using Entry = detail::RenderSystemState::SceneEntry;
        if (m_state->scenes.full()) {
            WG_LOG_ERROR(LOG_RENDER, "Too many scenes, the limit is {}", MAX_SCENES);
            return StatusCode::OutOfCapacity;
        }

        void* const storage = m_allocator.try_allocate(sizeof(Entry), alignof(Entry), WG_ALLOC_META("render scene"));
        if (storage == nullptr) {
            return StatusCode::OutOfMemory;
        }

        auto* const  entry  = std::construct_at(static_cast<Entry*>(storage), m_allocator, *m_state);
        const Status status = entry->state.initialize();
        if (!status) {
            std::destroy_at(entry);
            m_allocator.deallocate(entry);
            return status;
        }

        entry->scene.initialize();
        return m_state->scenes.emplace(entry);
    }

    void RenderSystem::destroy_scene(SceneHandle scene) noexcept {
        auto* const entry = m_state->scenes.get(scene);
        m_state->scenes.destroy(scene);
        std::destroy_at(entry);
        m_allocator.deallocate(entry);
    }

    RenderScene& RenderSystem::get_scene(SceneHandle scene) noexcept {
        return m_state->scenes.get(scene)->scene;
    }

#if WG_ENABLE_NON_RETAIL
    DebugViewDesc& RenderSystem::get_debug_view() noexcept {
        return m_state->debug.view;
    }

    const VisibilityCounters& RenderSystem::get_visibility() const noexcept {
        return m_state->debug.visibility;
    }

    const LightCounters& RenderSystem::get_light_counters() const noexcept {
        return m_state->debug.lights;
    }

    const EffectCounters& RenderSystem::get_effect_counters() const noexcept {
        return m_state->debug.effects;
    }

    Status RenderSystem::render_debug_ui(const DebugUiContext& context) noexcept {
        return m_state->debug_ui_pass.add(context);
    }
#endif

    void RenderSystem::swap_packets() noexcept {
        m_state->scenes.for_each([](SceneHandle, auto* entry) { entry->scene.swap_packets(); });
    }

    Status RenderSystem::apply_packets(rdg::RenderGraph& graph) noexcept {
        Status result;
        m_state->scenes.for_each([&](SceneHandle, auto* entry) {
            const Status status = entry->scene.apply(entry->scene.get_read_packet(), graph);
            result              = result ? status : result;
        });
        return result;
    }

    Status RenderSystem::add_renderer_type(StringId name, RendererFactory factory) noexcept {
        for (const auto& type : m_state->renderer_types) {
            if (type.name == name) {
                return StatusCode::InvalidArgument;
            }
        }

        return m_state->renderer_types.try_push_back({.name = name, .factory = factory}) != nullptr
                   ? StatusCode::Ok
                   : StatusCode::OutOfCapacity;
    }

    void RenderSystem::set_upscaler(const UpscalerType& type) noexcept {
        m_state->upscaler = type;
    }

    Result<RendererHandle> RenderSystem::create_renderer(const RendererDesc& desc) noexcept {
        const auto& types = m_state->renderer_types;
        const auto* type  = std::ranges::find(types, desc.implementation, [](const auto& entry) { return entry.name; });
        if (type == types.end()) {
            WG_LOG_ERROR(LOG_RENDER, "Unknown renderer");
            return StatusCode::NotFound;
        }

        if (m_state->renderers.full()) {
            WG_LOG_ERROR(LOG_RENDER, "Too many renderers, the limit is {}", MAX_RENDERERS);
            return StatusCode::OutOfCapacity;
        }

        const auto renderer = type->factory(*this, m_allocator, desc);
        WG_TRY(renderer.status());
        WG_ASSERT(
            m_state->passes.has_all(renderer.value()->get_material_passes()),
            "Add the passes of all renderers to RenderSystemDesc"
        );
        return m_state->renderers.emplace(detail::RenderSystemState::RendererEntry{.renderer = renderer.value()});
    }

    void RenderSystem::destroy_renderer(RendererHandle handle) noexcept {
        Renderer* const renderer = m_state->renderers.get(handle).renderer;
        m_state->renderers.destroy(handle);
        std::destroy_at(renderer);
        m_allocator.deallocate(renderer);
    }

    Renderer& RenderSystem::get_renderer(RendererHandle renderer) noexcept {
        return *m_state->renderers.get(renderer).renderer;
    }

    Result<Handle<Mesh>> RenderSystem::create_mesh(const MeshData& data) noexcept {
        m_state->check_between_frames();
        return m_state->geometry.create_mesh(data);
    }

    void RenderSystem::destroy_mesh(Handle<Mesh> mesh) noexcept {
        m_state->check_between_frames();
        m_state->geometry.destroy_mesh(mesh);
    }

    Result<Handle<Texture>> RenderSystem::create_texture(const TextureData& data) noexcept {
        m_state->check_between_frames();
        return m_state->textures.create_texture(data);
    }

    void RenderSystem::destroy_texture(Handle<Texture> texture) noexcept {
        m_state->check_between_frames();
        m_state->textures.destroy_texture(texture);
    }

    Result<Handle<Material>> RenderSystem::create_engine_material(const EngineMaterialDesc& desc) noexcept {
        m_state->check_between_frames();
        return m_state->materials.create_material(
            {.blend = desc.blend, .shading = desc.shading, .two_sided = desc.two_sided},
            m_state->get_library(),
            m_state->passes
        );
    }

    void RenderSystem::destroy_material(Handle<Material> material) noexcept {
        m_state->check_between_frames();
        m_state->materials.destroy_material(material);
    }

    Result<Handle<MaterialInstance>>
    RenderSystem::create_engine_instance(Handle<Material> material, const EngineMaterialValues& values) noexcept {
        m_state->check_between_frames();
        return m_state->materials.create_instance(material, to_material_values(values));
    }

    void
    RenderSystem::set_engine_values(Handle<MaterialInstance> instance, const EngineMaterialValues& values) noexcept {
        m_state->check_between_frames();
        m_state->materials.set_values(instance, to_material_values(values));
    }

    Result<Handle<MaterialInstance>>
    RenderSystem::create_material_instance(Handle<Material> material, const MaterialOverrides& overrides) noexcept {
        m_state->check_between_frames();
        detail::Materials&             materials = m_state->materials;
        const Handle<MaterialInstance> instance  = materials.reserve_instance();
        if (!instance) {
            WG_LOG_ERROR(LOG_RENDER, "Too many material instances. Raise render.max_material_instances");
            return StatusCode::OutOfCapacity;
        }

        materials.open_instance(instance, material);
        Status status;
        for (const MaterialOverrides::Parameter& parameter : overrides.parameters) {
            status = status ? materials.set_parameter(instance, parameter.name, parameter.value) : status;
        }

        for (const MaterialOverrides::TextureSlot& slot : overrides.textures) {
            status = status ? materials.set_texture(instance, slot.name, slot.texture) : status;
        }

        if (!status) {
            WG_LOG_ERROR(LOG_RENDER, "The material does not have all overridden parameters and textures");
            materials.destroy_instance(instance);
            return status;
        }

        return instance;
    }

    Result<Handle<Material>>
    RenderSystem::create_material(const MaterialDesc& desc, Span<const byte> library) noexcept {
        m_state->check_between_frames();
        detail::Materials&     materials = m_state->materials;
        const Handle<Material> material  = materials.reserve_material();
        if (!material) {
            return StatusCode::OutOfCapacity;
        }

        const auto shaders = shader::ShaderLibrary::open(library);
        Status     status  = detail::is_valid_material(desc) ? shaders.status() : StatusCode::CorruptData;
        if (status) {
            const detail::MaterialTraits traits{
                .blend     = desc.blend,
                .shading   = desc.shading,
                .two_sided = desc.two_sided
            };
            status = materials.create_pipelines(material, traits, shaders.value(), m_state->passes);
        }

        if (!status) {
            materials.destroy_material(material);
            return status;
        }

        materials.open_material(material, desc);
        return material;
    }

    Result<Handle<MaterialInstance>> RenderSystem::create_material_instance(const MaterialInstanceDesc& desc) noexcept {
        detail::Materials&             materials = m_state->materials;
        const Handle<MaterialInstance> instance  = materials.reserve_instance();
        if (!instance) {
            return StatusCode::OutOfCapacity;
        }

        if (const Status status = materials.open_instance(instance, desc); !status) {
            materials.destroy_instance(instance);
            return status;
        }

        return instance;
    }

    void RenderSystem::destroy_material_instance(Handle<MaterialInstance> instance) noexcept {
        m_state->check_between_frames();
        m_state->materials.destroy_instance(instance);
    }

    Result<Handle<LightProbes>> RenderSystem::create_light_probes(const LightProbesData& data) noexcept {
        return m_state->light_probes.create(data);
    }

    void RenderSystem::destroy_light_probes(Handle<LightProbes> probes) noexcept {
        m_state->light_probes.destroy(probes);
    }

    Result<Handle<Decal>> RenderSystem::create_decal(const DecalDesc& desc) noexcept {
        const Handle<Decal> decal = m_state->effects.decals.try_emplace(desc, true);
        return decal ? Result<Handle<Decal>>(decal) : StatusCode::OutOfCapacity;
    }

    void RenderSystem::destroy_decal(Handle<Decal> decal) noexcept {
        m_state->effects.decals.destroy(decal);
    }

    Result<Handle<LensFlare>> RenderSystem::create_lens_flare(Span<const FlareElement> elements) noexcept {
        using detail::LensFlareRecord;
        WG_VERIFY(elements.size() <= LensFlareRecord::MAX_ELEMENTS, "A lens flare has too many elements");
        const Handle<LensFlare> flare = m_state->effects.lens_flares.try_emplace();
        if (!flare) {
            return StatusCode::OutOfCapacity;
        }

        LensFlareRecord& record = m_state->effects.lens_flares.get(flare);
        for (const FlareElement& element : elements) {
            record.elements.push_back(element);
        }

        return flare;
    }

    Result<Handle<ScreenEffect>>
    RenderSystem::create_screen_effect(const ScreenEffectDesc& desc, Span<const byte> library) noexcept {
        detail::ScreenEffects&     effects = m_state->screen_effects;
        const Handle<ScreenEffect> effect  = effects.reserve();
        if (!effect) {
            return StatusCode::OutOfCapacity;
        }

        if (const Status status = effects.prepare(effect, desc, library); !status) {
            effects.destroy(effect);
            return status;
        }

        effects.open(effect, desc);
        return effect;
    }

    void RenderSystem::destroy_screen_effect(Handle<ScreenEffect> effect) noexcept {
        m_state->screen_effects.destroy(effect);
    }

    void RenderSystem::destroy_lens_flare(Handle<LensFlare> flare) noexcept {
        m_state->effects.lens_flares.destroy(flare);
    }

    RenderSystemStats RenderSystem::get_stats() const noexcept {
        return {
            .mesh_count              = m_state->geometry.get_mesh_count(),
            .texture_count           = m_state->textures.get_texture_count(),
            .changing_textures       = m_state->textures.get_change_count(),
            .material_count          = m_state->materials.get_material_count(),
            .material_instance_count = m_state->materials.get_instance_count(),
            .geometry_memory         = m_state->geometry.get_used_memory(),
            .waiting_bytes           = m_state->geometry.get_waiting_bytes(),
            .uploaded_bytes          = m_state->uploaded_bytes,
        };
    }

} // namespace wmoge::render
