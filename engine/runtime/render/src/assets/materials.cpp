// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "../passes/gbuffer_pass_internal.hpp"
#include "../pipelines_internal.hpp"
#include "../scene/handle_table_internal.hpp"
#include "materials_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/material_forward_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/material_gbuffer_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/material_transparent_vs_ps.generated.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        namespace forward_shader     = shaders::material_forward_vs_ps;
        namespace gbuffer_shader     = shaders::material_gbuffer_vs_ps;
        namespace transparent_shader = shaders::material_transparent_vs_ps;

        [[nodiscard]] StringView get_state(const MaterialTraits& traits, bool is_mirrored) noexcept {
            if (traits.two_sided) {
                return "two_sided";
            }

            return is_mirrored ? "mirrored" : "one_sided";
        }

        [[nodiscard]] StringView get_transparent_state(const MaterialTraits& traits, bool is_mirrored) noexcept {
            const bool is_additive = traits.blend == BlendMode::Additive;
            if (traits.two_sided) {
                return is_additive ? "additive_two_sided" : "alpha_two_sided";
            }

            if (is_mirrored) {
                return is_additive ? "additive_mirrored" : "alpha_mirrored";
            }

            return is_additive ? "additive_one_sided" : "alpha_one_sided";
        }

        Result<rhi::GraphicsPipelineHandle> create_forward_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const MaterialTraits&        traits,
            bool                         is_mirrored
        ) noexcept {
            return create_graphics_pipeline(
                device,
                library,
                forward_shader::FORWARD_PASS,
                {
                    .option_index = forward_shader::get_forward_variant(
                        {.shading = static_cast<forward_shader::Shading>(traits.shading)}
                    ),
                    .state         = get_state(traits, is_mirrored),
                    .color_formats = {&LIGHT_FORMAT, 1},
                    .depth_format  = DEPTH_FORMAT,
                }
            );
        }

        Result<rhi::GraphicsPipelineHandle> create_gbuffer_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const MaterialTraits&        traits,
            bool                         is_mirrored
        ) noexcept {
            return create_graphics_pipeline(
                device,
                library,
                gbuffer_shader::GBUFFER_PASS,
                {
                    .option_index  = gbuffer_shader::get_gbuffer_variant({
                        .shading   = static_cast<gbuffer_shader::Shading>(traits.shading),
                        .is_cutout = traits.blend == BlendMode::Cutout,
                    }),
                    .state         = get_state(traits, is_mirrored),
                    .color_formats = GBuffer::COLOR_FORMATS,
                    .depth_format  = DEPTH_FORMAT,
                }
            );
        }

        Result<rhi::GraphicsPipelineHandle> create_transparent_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const MaterialTraits&        traits,
            bool                         is_mirrored
        ) noexcept {
            constexpr rhi::Format FORMATS[] = {LIGHT_FORMAT, REACTIVE_FORMAT};
            return create_graphics_pipeline(
                device,
                library,
                transparent_shader::TRANSPARENT_PASS,
                {
                    .option_index = transparent_shader::get_transparent_variant(
                        {.shading  = static_cast<transparent_shader::Shading>(traits.shading),
                         .blending = traits.blend == BlendMode::Additive ? transparent_shader::Blending::Additive
                                                                         : transparent_shader::Blending::Alpha}
                    ),
                    .state         = get_transparent_state(traits, is_mirrored),
                    .color_formats = FORMATS,
                    .depth_format  = DEPTH_FORMAT,
                }
            );
        }

    } // namespace

    Materials::Materials(Allocator& allocator, rhi::Device& device) noexcept
        : m_device(device),
          m_materials(allocator),
          m_instances(allocator),
          m_values(allocator),
          m_textures(allocator),
          m_user_counts(allocator),
          m_parents(allocator),
          m_waiting(allocator) {}

    Status Materials::initialize(const RendererSettings& settings) noexcept {
        const u32 count = settings.max_material_instances;
        WG_TRY(m_materials.try_reserve(settings.max_materials, WG_ALLOC_META("render materials")));
        WG_TRY(m_instances.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_values.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_textures.try_reserve(usize{count} * MaterialValues::TEXTURE_COUNT, WG_ALLOC_META("render materials")));
        WG_TRY(m_user_counts.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_parents.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_waiting.try_reserve(count, WG_ALLOC_META("render materials")));
        m_values.resize(count);
        m_textures.resize(usize{count} * MaterialValues::TEXTURE_COUNT);
        m_user_counts.resize(count);
        m_parents.resize(count);
        return m_buffer.create(m_device, "materials", u64{count} * sizeof(shaders::scene::Material));
    }

    void Materials::shutdown() noexcept {
        m_materials.for_each([&](Handle<Material>, MaterialRecord& material) { destroy_pipelines(material); });
        m_instances.release();
        m_materials.release();
        m_buffer.destroy(m_device);
    }

    Result<Handle<Material>> Materials::create_material(
        const MaterialTraits&        traits,
        const shader::ShaderLibrary* library,
        MaterialPasses               passes
    ) noexcept {
        const Handle<Material> handle = reserve_material();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many materials. Raise render.max_materials");
            return StatusCode::OutOfCapacity;
        }

        m_materials.get(handle).traits = traits;
        if (library != nullptr) {
            const Status status = create_pipelines(handle, traits, *library, passes);
            if (!status) {
                destroy_material(handle);
                return status;
            }
        }

        return handle;
    }

    void Materials::destroy_material(Handle<Material> handle) noexcept {
        close_material(handle);
        m_materials.destroy(handle);
    }

    Handle<Material> Materials::reserve_material() noexcept {
        return m_materials.try_emplace();
    }

    Status Materials::create_pipelines(
        Handle<Material>             handle,
        const MaterialTraits&        traits,
        const shader::ShaderLibrary& library,
        MaterialPasses               passes
    ) noexcept {
        MaterialRecord& material = m_materials.get(handle);
        material.traits          = traits;

        // Two-sided materials draw mirrored objects with the same pipeline.
        const usize count      = traits.two_sided ? 1 : MaterialRecord::SIDE_COUNT;
        const auto  create_all = [&](MaterialPass pass, auto create, auto& pipelines) -> Status {
            for (usize i = 0; i < count && passes.has(pass); ++i) {
                const auto pipeline = create(m_device, library, traits, i != 0);
                WG_TRY(pipeline.status());
                pipelines[i] = pipeline.value();
            }

            return StatusCode::Ok;
        };
        if (traits.is_transparent()) {
            return create_all(MaterialPass::Transparent, &create_transparent_pipeline, material.transparent);
        }

        WG_TRY(create_all(MaterialPass::GBuffer, &create_gbuffer_pipeline, material.gbuffer));
        return create_all(MaterialPass::Forward, &create_forward_pipeline, material.forward);
    }

    void Materials::open_material(Handle<Material> handle, const MaterialDesc& desc) noexcept {
        m_materials.get(handle).desc = &desc;
    }

    void Materials::close_material(Handle<Material> handle) noexcept {
        MaterialRecord& material = m_materials.get(handle);
        WG_VERIFY(material.instance_count == 0, "Remove all instances of a material first");
        destroy_pipelines(material);
        material = {};
    }

    void Materials::destroy_pipelines(MaterialRecord& material) noexcept {
        for (usize i = 0; i < MaterialRecord::SIDE_COUNT; ++i) {
            destroy_pipeline(m_device, material.gbuffer[i]);
            destroy_pipeline(m_device, material.forward[i]);
            destroy_pipeline(m_device, material.transparent[i]);
        }
    }

    Result<Handle<MaterialInstance>>
    Materials::create_instance(Handle<Material> material, const MaterialValues& values) noexcept {
        MaterialRecord&                record = m_materials.get(material);
        const Handle<MaterialInstance> handle = reserve_instance();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many material instances. Raise render.max_material_instances");
            return StatusCode::OutOfCapacity;
        }

        ++record.instance_count;
        m_instances.get(handle).material = material;
        m_parents[get_index(handle)]     = material;
        set_values(handle, values);
        return handle;
    }

    Handle<MaterialInstance> Materials::reserve_instance() noexcept {
        return m_instances.try_emplace();
    }

    bool is_valid_material(const MaterialDesc& desc) noexcept {
        usize value_count = 0;
        for (const MaterialParameter& parameter : desc.parameters) {
            const usize size = parameter.value.view().size();
            if (size == 0 || size > 4) {
                return false;
            }

            value_count += size;
        }

        return value_count <= MaterialValues::SPARKLES_PARAMETER
               && desc.textures.view().size() <= MaterialValues::CUTOUT_TEXTURE && desc.blend <= BlendMode::Additive
               && desc.shading <= ShadingModel::Unlit;
    }

    Status Materials::open_instance(Handle<MaterialInstance> instance, const MaterialInstanceDesc& desc) noexcept {
        open_instance(instance, desc.parent.handle());
        for (const ParameterOverride& changed : desc.parameters) {
            WG_TRY(set_parameter(instance, changed.name, changed.value.view()));
        }

        for (const TextureOverride& changed : desc.textures) {
            WG_TRY(set_texture(instance, changed.name, changed.texture.handle()));
        }

        if (desc.cutout_texture.handle()) {
            set_cutout_texture(instance, desc.cutout_texture.handle());
        }

        return StatusCode::Ok;
    }

    void Materials::open_instance(Handle<MaterialInstance> instance, Handle<Material> handle) noexcept {
        MaterialRecord& material = m_materials.get(handle);
        WG_VERIFY(material.desc != nullptr, "Only loaded materials have defaults");
        ++material.instance_count;
        m_instances.get(instance).material = handle;
        m_parents[get_index(instance)]     = handle;

        const MaterialDesc& desc = *material.desc;
        MaterialValues      values;
        usize               offset = 0;
        for (const MaterialParameter& parameter : desc.parameters) {
            const Span<const f32> value = parameter.value.view();
            std::ranges::copy(value, values.gpu.parameters + offset);
            offset += value.size();
        }

        const auto slots = desc.textures.view();
        for (usize i = 0; i < slots.size(); ++i) {
            values.textures[i] = {
                .texture = slots[i].texture.handle(),
                .use     = slots[i].use,
                .filter  = slots[i].filter,
                .wrap    = slots[i].wrap,
            };
        }

        values.gpu.parameters[MaterialValues::CUTOUT_PARAMETER]   = desc.cutout_value;
        values.gpu.parameters[MaterialValues::SPARKLES_PARAMETER] = desc.sparkles ? 1.0f : 0.0f;
        values.textures[MaterialValues::CUTOUT_TEXTURE]           = {
            .texture = desc.cutout_texture.handle(),
            .use     = TextureUse::Color,
        };
        set_values(instance, values);
    }

    const MaterialDesc* Materials::find_description(Handle<MaterialInstance> instance) const noexcept {
        const Handle<Material> material = m_instances.get(instance).material;
        return material ? m_materials.get(material).desc : nullptr;
    }

    Materials::ParameterPlace
    Materials::find_parameter(Handle<MaterialInstance> instance, StringId name) const noexcept {
        const MaterialDesc* const desc = find_description(instance);
        if (desc != nullptr) {
            u32 offset = 0;
            for (const MaterialParameter& parameter : desc->parameters) {
                const auto size = static_cast<u32>(parameter.value.view().size());
                if (parameter.name == name) {
                    return {.offset = offset, .size = size};
                }

                offset += size;
            }
        }

        return {};
    }

    Status Materials::set_parameter(Handle<MaterialInstance> instance, StringId name, Span<const f32> value) noexcept {
        const ParameterPlace place = find_parameter(instance, name);
        if (place.size == 0 || place.size != value.size()) {
            return StatusCode::NotFound;
        }

        std::ranges::copy(value, m_values[get_index(instance)].parameters + place.offset);
        mark_waiting(instance);
        return StatusCode::Ok;
    }

    Status Materials::set_parameter(Handle<MaterialInstance> instance, StringId name, const Vec4& value) noexcept {
        const f32            numbers[] = {value.x, value.y, value.z, value.w};
        const ParameterPlace place     = find_parameter(instance, name);
        return place.size != 0 ? set_parameter(instance, name, Span<const f32>(numbers).first(place.size))
                               : Status(StatusCode::NotFound);
    }

    Status Materials::set_texture(Handle<MaterialInstance> instance, StringId name, Handle<Texture> texture) noexcept {
        const MaterialDesc* const desc = find_description(instance);
        if (desc != nullptr) {
            const auto slots = desc->textures.view();
            for (usize i = 0; i < slots.size(); ++i) {
                if (slots[i].name == name) {
                    get_texture_slots(instance)[i].texture = texture;
                    mark_waiting(instance);
                    return StatusCode::Ok;
                }
            }
        }

        return StatusCode::NotFound;
    }

    void Materials::set_cutout_texture(Handle<MaterialInstance> instance, Handle<Texture> texture) noexcept {
        get_texture_slots(instance)[MaterialValues::CUTOUT_TEXTURE].texture = texture;
        mark_waiting(instance);
    }

    MaterialTexture* Materials::get_texture_slots(Handle<MaterialInstance> instance) noexcept {
        return m_textures.data() + usize{get_index(instance)} * MaterialValues::TEXTURE_COUNT;
    }

    void Materials::set_values(Handle<MaterialInstance> instance, const MaterialValues& values) noexcept {
        m_has_sparkles |= values.gpu.parameters[MaterialValues::SPARKLES_PARAMETER] > 0.0f;
        m_values[get_index(instance)] = values.gpu;
        std::ranges::copy(values.textures, get_texture_slots(instance));
        mark_waiting(instance);
    }

    void Materials::destroy_instance(Handle<MaterialInstance> handle) noexcept {
        close_instance(handle);
        m_instances.destroy(handle);
    }

    void Materials::close_instance(Handle<MaterialInstance> handle) noexcept {
        MaterialInstanceRecord& instance = m_instances.get(handle);
        WG_VERIFY(m_user_counts[get_index(handle)] == 0, "Remove everything that uses a material instance first");
        if (instance.is_waiting) {
            // Removal is rare, and the list must keep room for every slot.
            for (usize i = 0; i < m_waiting.size(); ++i) {
                if (m_waiting[i] == handle) {
                    m_waiting.remove_swap(i);
                    break;
                }
            }
        }

        if (instance.material) {
            --m_materials.get(instance.material).instance_count;
        }

        std::fill_n(get_texture_slots(handle), MaterialValues::TEXTURE_COUNT, MaterialTexture{});
        instance = {};
    }

    void Materials::add_user(Handle<MaterialInstance> instance) noexcept {
        WG_VERIFY(m_instances.is_valid(instance));
        ++m_user_counts[get_index(instance)];
    }

    void Materials::mark_waiting(Handle<MaterialInstance> handle) noexcept {
        MaterialInstanceRecord& instance = m_instances.get(handle);
        if (!instance.is_waiting) {
            instance.is_waiting = true;
            m_waiting.push_back(handle);
        }
    }

    void Materials::mark_users_of_changed_textures(Textures& textures) noexcept {
        if (!textures.take_changed()) {
            return;
        }

        m_instances.for_each([&](Handle<MaterialInstance> handle, MaterialInstanceRecord&) {
            const bool is_changed = std::ranges::any_of(get_textures(get_index(handle)), [&](const auto& entry) {
                const TextureRecord* const texture = entry.texture ? textures.find(entry.texture) : nullptr;
                return texture != nullptr && texture->has_changed;
            });
            if (is_changed) {
                mark_waiting(handle);
            }
        });
        textures.clear_changed();
    }

    u64 Materials::update(rdg::RenderGraph& graph, const UploadPipelines& pipelines, Textures& textures) noexcept {
        m_buffer.import(graph, "materials");
        mark_users_of_changed_textures(textures);
        return upload(graph, pipelines, textures);
    }

    u64 Materials::upload(rdg::RenderGraph& graph, const UploadPipelines& pipelines, Textures& textures) noexcept {
        if (m_waiting.empty()) {
            return 0;
        }

        RecordUpload records;
        if (!records.initialize(m_device, static_cast<u32>(m_waiting.size()), sizeof(shaders::scene::Material))) {
            return 0; // The frame memory is full. Try again in the next frame.
        }

        for (const Handle<MaterialInstance> handle : m_waiting) {
            const u32                 index   = get_index(handle);
            shaders::scene::Material& values  = m_values[index];
            const auto                entries = get_textures(index);
            for (usize i = 0; i < entries.size(); ++i) {
                const MaterialTexture& entry = entries[i];
                values.textures[i]           = (textures.get_sampler_index(entry.filter, entry.wrap) << 16)
                                               | textures.get_shader_index(entry.texture, entry.use);
            }

            records.add(index, values);
            m_instances.get(handle).is_waiting = false;
        }

        m_waiting.clear();
        records.add_copy_pass(
            graph,
            "upload materials",
            pipelines,
            {.buffer = m_buffer, .stride = sizeof(shaders::scene::Material)}
        );
        return records.get_size();
    }

} // namespace wmoge::render::detail
