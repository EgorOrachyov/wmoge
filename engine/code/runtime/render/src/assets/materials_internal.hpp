// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/record_upload_internal.hpp"

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/engine/shaders/scene.generated.hpp>
#include <wmoge/render/material.generated.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/shader/shader_library.hpp>

namespace wmoge::render::detail {

    /** @brief Formats of the images that material passes fill. */
    inline constexpr rhi::Format LIGHT_FORMAT = rhi::Format::Rgba16Float;
    inline constexpr rhi::Format DEPTH_FORMAT = rhi::Format::D32Float;

    /** @brief Properties that decide how a material is drawn. */
    struct MaterialTraits {
        BlendMode    blend     = BlendMode::Opaque;
        ShadingModel shading   = ShadingModel::Lit;
        bool         two_sided = false;

        [[nodiscard]] bool is_transparent() const noexcept {
            return blend == BlendMode::Transparent || blend == BlendMode::Additive;
        }
    };

    struct MaterialRecord {
        MaterialTraits              traits;
        rhi::GraphicsPipelineHandle forward; ///< Opaque and cutout materials.
        rhi::GraphicsPipelineHandle transparent;
        u32                         instance_count = 0;
    };

    struct MaterialInstanceRecord {
        Handle<Material> material;
        bool             is_waiting = false;
    };

    /** @brief Materials with their pipelines and the table of their instances. */
    class Materials {
    public:
        Materials(Allocator& allocator, rhi::Device& device) noexcept;

        Status initialize(const RendererSettings& settings) noexcept;
        void shutdown() noexcept;

        /** @brief Create the pipelines for the given passes. Without a library, the material cannot be drawn. */
        [[nodiscard]] Result<Handle<Material>> create_material(
            const MaterialTraits&        traits,
            const shader::ShaderLibrary* library,
            MaterialPasses               passes
        ) noexcept;
        void destroy_material(Handle<Material> material) noexcept;

        [[nodiscard]] Result<Handle<MaterialInstance>>
        create_instance(Handle<Material> material, const shaders::scene::Material& values) noexcept;
        void set_values(Handle<MaterialInstance> instance, const shaders::scene::Material& values) noexcept;
        void destroy_instance(Handle<MaterialInstance> instance) noexcept;

        [[nodiscard]] const MaterialRecord& get(Handle<Material> material) const noexcept {
            return m_materials.get(material);
        }

        [[nodiscard]] const MaterialInstanceRecord& get(Handle<MaterialInstance> instance) const noexcept {
            return m_instances.get(instance);
        }

        /** @brief Count the objects that use an instance, which cannot be destroyed before they are gone. */
        void add_user(Handle<MaterialInstance> instance) noexcept;
        void remove_user(u32 instance_index) noexcept { --m_user_counts[instance_index]; }

        /** @brief Upload changed instances and return the bytes. */
        u64 update(rdg::RenderGraph& graph, const UploadPipelines& pipelines) noexcept;

        [[nodiscard]] const PersistentBuffer& get_buffer() const noexcept { return m_buffer; }
        [[nodiscard]] u32 get_material_count() const noexcept { return static_cast<u32>(m_materials.size()); }
        [[nodiscard]] u32 get_instance_count() const noexcept { return static_cast<u32>(m_instances.size()); }

    private:
        void mark_waiting(Handle<MaterialInstance> handle) noexcept;
        void destroy_pipelines(MaterialRecord& material) noexcept;

    private:
        rhi::Device&                                          m_device;
        BoundedPool<MaterialRecord, Material>                 m_materials;
        BoundedPool<MaterialInstanceRecord, MaterialInstance> m_instances;
        Array<shaders::scene::Material>                       m_values; ///< Copy of the table on the GPU.
        Array<u32>                                            m_user_counts;
        Array<Handle<MaterialInstance>>                       m_waiting; ///< Changed since the last upload.
        PersistentBuffer                                      m_buffer;
    };

} // namespace wmoge::render::detail
