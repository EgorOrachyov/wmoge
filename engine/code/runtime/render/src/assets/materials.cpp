// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "../pipelines_internal.hpp"
#include "../scene/handle_table_internal.hpp"
#include "materials_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/material_forward_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/material_transparent_vs_ps.generated.hpp>

namespace wmoge::render::detail {

    namespace {

        namespace forward_shader     = shaders::material_forward_vs_ps;
        namespace transparent_shader = shaders::material_transparent_vs_ps;

        [[nodiscard]] StringView get_transparent_state(const MaterialTraits& traits) noexcept {
            if (traits.blend == BlendMode::Additive) {
                return traits.two_sided ? "additive_two_sided" : "additive_one_sided";
            }

            return traits.two_sided ? "alpha_two_sided" : "alpha_one_sided";
        }

        Result<rhi::GraphicsPipelineHandle> create_forward_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const MaterialTraits&        traits
        ) noexcept {
            return create_graphics_pipeline(
                device,
                library,
                forward_shader::FORWARD_PASS,
                {
                    .option_index = forward_shader::get_forward_variant(
                        {.shading = static_cast<forward_shader::Shading>(traits.shading)}
                    ),
                    .state         = traits.two_sided ? "two_sided" : "one_sided",
                    .color_formats = {&LIGHT_FORMAT, 1},
                    .depth_format  = DEPTH_FORMAT,
                }
            );
        }

        Result<rhi::GraphicsPipelineHandle> create_transparent_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const MaterialTraits&        traits
        ) noexcept {
            return create_graphics_pipeline(
                device,
                library,
                transparent_shader::TRANSPARENT_PASS,
                {
                    .option_index = transparent_shader::get_transparent_variant(
                        {.shading = static_cast<transparent_shader::Shading>(traits.shading)}
                    ),
                    .state         = get_transparent_state(traits),
                    .color_formats = {&LIGHT_FORMAT, 1},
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
          m_user_counts(allocator),
          m_waiting(allocator) {}

    Status Materials::initialize(const RendererSettings& settings) noexcept {
        const u32 count = settings.max_material_instances;
        WG_TRY(m_materials.try_reserve(settings.max_materials, WG_ALLOC_META("render materials")));
        WG_TRY(m_instances.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_values.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_user_counts.try_reserve(count, WG_ALLOC_META("render materials")));
        WG_TRY(m_waiting.try_reserve(count, WG_ALLOC_META("render materials")));
        m_values.resize(count);
        m_user_counts.resize(count);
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
        const Handle<Material> handle = m_materials.try_emplace();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many materials. Raise render.max_materials");
            return StatusCode::OutOfCapacity;
        }

        MaterialRecord& material = m_materials.get(handle);
        material.traits          = traits;
        if (library == nullptr) {
            return handle;
        }

        const bool is_transparent = traits.is_transparent();
        Status     status;
        if (is_transparent && passes.has(MaterialPass::Transparent)) {
            const auto pipeline = create_transparent_pipeline(m_device, *library, traits);
            status              = pipeline.status();
            if (pipeline) {
                material.transparent = pipeline.value();
            }
        } else if (!is_transparent && passes.has(MaterialPass::Forward)) {
            const auto pipeline = create_forward_pipeline(m_device, *library, traits);
            status              = pipeline.status();
            if (pipeline) {
                material.forward = pipeline.value();
            }
        }

        if (!status) {
            destroy_material(handle);
            return status;
        }

        return handle;
    }

    void Materials::destroy_material(Handle<Material> handle) noexcept {
        MaterialRecord& material = m_materials.get(handle);
        WG_VERIFY(material.instance_count == 0, "Destroy all instances of a material first");
        destroy_pipelines(material);
        m_materials.destroy(handle);
    }

    void Materials::destroy_pipelines(MaterialRecord& material) noexcept {
        destroy_pipeline(m_device, material.forward);
        destroy_pipeline(m_device, material.transparent);
    }

    Result<Handle<MaterialInstance>>
    Materials::create_instance(Handle<Material> material, const shaders::scene::Material& values) noexcept {
        MaterialRecord&                record = m_materials.get(material);
        const Handle<MaterialInstance> handle = m_instances.try_emplace(MaterialInstanceRecord{.material = material});
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many material instances. Raise render.max_material_instances");
            return StatusCode::OutOfCapacity;
        }

        ++record.instance_count;
        set_values(handle, values);
        return handle;
    }

    void Materials::set_values(Handle<MaterialInstance> instance, const shaders::scene::Material& values) noexcept {
        m_values[get_index(instance)] = values;
        mark_waiting(instance);
    }

    void Materials::destroy_instance(Handle<MaterialInstance> handle) noexcept {
        const MaterialInstanceRecord& instance = m_instances.get(handle);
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

        --m_materials.get(instance.material).instance_count;
        m_instances.destroy(handle);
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

    u64 Materials::update(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept {
        m_buffer.import(graph, "materials");
        if (m_waiting.empty()) {
            return 0;
        }

        RecordUpload records;
        if (!records.initialize(m_device, static_cast<u32>(m_waiting.size()), sizeof(shaders::scene::Material))) {
            return 0; // The frame memory is full. Try again in the next frame.
        }

        for (const Handle<MaterialInstance> handle : m_waiting) {
            records.add(get_index(handle), m_values[get_index(handle)]);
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
