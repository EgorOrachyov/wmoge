// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../scene/record_upload_internal.hpp"
#include "textures_internal.hpp"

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
    inline constexpr rhi::Format LIGHT_FORMAT    = rhi::Format::Rgba16Float;
    inline constexpr rhi::Format REACTIVE_FORMAT = rhi::Format::R8Unorm;
    inline constexpr rhi::Format DEPTH_FORMAT    = rhi::Format::D32Float;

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
        static constexpr usize SIDE_COUNT = 2; ///< Normal and mirrored objects.

        MaterialTraits              traits;
        const MaterialDesc*         desc = nullptr;      ///< Names and defaults of a loaded asset.
        rhi::GraphicsPipelineHandle gbuffer[SIDE_COUNT]; ///< Opaque and cutout materials.
        rhi::GraphicsPipelineHandle forward[SIDE_COUNT]; ///< Opaque and cutout materials.
        rhi::GraphicsPipelineHandle transparent[SIDE_COUNT];
        u32                         instance_count = 0;
    };

    /** @brief Texture of a material instance. Its index changes while the texture is streamed. */
    struct MaterialTexture {
        Handle<Texture> texture; ///< Null selects a neutral replacement.
        TextureUse      use    = TextureUse::Mask;
        TextureFilter   filter = TextureFilter::Linear;
        TextureWrap     wrap   = TextureWrap::Repeat;
    };

    /** @brief Content of a material instance. */
    struct MaterialValues {
        static constexpr usize TEXTURE_COUNT   = 16;
        static constexpr usize PARAMETER_COUNT = 64;

        /** @brief Places that shaders without a graph read. Graphs use the ones before. */
        static constexpr usize CUTOUT_TEXTURE   = TEXTURE_COUNT - 1;
        static constexpr usize CUTOUT_PARAMETER = PARAMETER_COUNT - 1;

        /** @brief Above zero for materials with sparkles. */
        static constexpr usize SPARKLES_PARAMETER = PARAMETER_COUNT - 2;

        shaders::scene::Material gpu; ///< The indices of the textures are filled in later.
        MaterialTexture          textures[TEXTURE_COUNT];
    };

    struct MaterialInstanceRecord {
        Handle<Material> material;
        bool             is_waiting = false;
    };

    /** @brief Return whether all values fit in front of the values that the engine adds. */
    [[nodiscard]] bool is_valid_material(const MaterialDesc& desc) noexcept;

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

        // Materials of assets have slots that stay reserved while the material is loaded and unloaded.

        /** @brief Return null if all slots are in use. */
        [[nodiscard]] Handle<Material> reserve_material() noexcept;

        /** @brief Create the pipelines of a reserved material on any thread. */
        Status create_pipelines(
            Handle<Material>             material,
            const MaterialTraits&        traits,
            const shader::ShaderLibrary& library,
            MaterialPasses               passes
        ) noexcept;

        /** @brief Add the description, which must stay valid until the material is closed. */
        void open_material(Handle<Material> material, const MaterialDesc& desc) noexcept;
        void close_material(Handle<Material> material) noexcept;

        [[nodiscard]] Result<Handle<MaterialInstance>>
        create_instance(Handle<Material> material, const MaterialValues& values) noexcept;
        void set_values(Handle<MaterialInstance> instance, const MaterialValues& values) noexcept;
        void destroy_instance(Handle<MaterialInstance> instance) noexcept;

        /** @brief Return null if all slots are in use. */
        [[nodiscard]] Handle<MaterialInstance> reserve_instance() noexcept;

        /** @brief Fill a reserved instance with the defaults of a loaded material. */
        void open_instance(Handle<MaterialInstance> instance, Handle<Material> material) noexcept;

        /** @brief Also set the values of the description. Return NotFound for unknown names. */
        Status open_instance(Handle<MaterialInstance> instance, const MaterialInstanceDesc& desc) noexcept;
        void close_instance(Handle<MaterialInstance> instance) noexcept;

        /** @brief Return NotFound if the material does not have the parameter with as many numbers. */
        Status set_parameter(Handle<MaterialInstance> instance, StringId name, Span<const f32> value) noexcept;

        /** @brief Change a parameter of any size. Return NotFound if it does not exist. */
        Status set_parameter(Handle<MaterialInstance> instance, StringId name, const Vec4& value) noexcept;
        Status set_texture(Handle<MaterialInstance> instance, StringId name, Handle<Texture> texture) noexcept;
        void set_cutout_texture(Handle<MaterialInstance> instance, Handle<Texture> texture) noexcept;

        [[nodiscard]] bool is_valid(Handle<MaterialInstance> instance) const noexcept {
            return m_instances.is_valid(instance);
        }

        [[nodiscard]] const MaterialRecord& get(Handle<Material> material) const noexcept {
            return m_materials.get(material);
        }

        [[nodiscard]] const MaterialInstanceRecord& get(Handle<MaterialInstance> instance) const noexcept {
            return m_instances.get(instance);
        }

        /** @brief Count the objects that use an instance, which cannot be destroyed before they are gone. */
        void add_user(Handle<MaterialInstance> instance) noexcept;
        void remove_user(u32 instance_index) noexcept { --m_user_counts[instance_index]; }

        /** @brief Return the textures of an instance selected by the index of its handle. */
        [[nodiscard]] Handle<Material> get_material(u32 instance_index) const noexcept {
            return m_parents[instance_index];
        }

        [[nodiscard]] Span<const MaterialTexture> get_textures(u32 instance_index) const noexcept {
            return m_textures.as_span().subspan(
                usize{instance_index} * MaterialValues::TEXTURE_COUNT,
                MaterialValues::TEXTURE_COUNT
            );
        }

        /** @brief Begin a frame and upload changed instances. Return the bytes. */
        u64 update(rdg::RenderGraph& graph, const UploadPipelines& pipelines, Textures& textures) noexcept;

        /** @brief Upload instances that changed since the last upload in the same frame. Return the bytes. */
        u64 upload(rdg::RenderGraph& graph, const UploadPipelines& pipelines, Textures& textures) noexcept;

        /** @brief Return whether any instance so far had a material with sparkles. */
        [[nodiscard]] bool has_sparkles() const noexcept { return m_has_sparkles; }
        [[nodiscard]] const PersistentBuffer& get_buffer() const noexcept { return m_buffer; }
        [[nodiscard]] u32 get_material_count() const noexcept { return static_cast<u32>(m_materials.size()); }
        [[nodiscard]] u32 get_instance_count() const noexcept { return static_cast<u32>(m_instances.size()); }

    private:
        /** @brief Position and size of a parameter in the values of its instances. */
        struct ParameterPlace {
            u32 offset = 0;
            u32 size   = 0; ///< Zero if the parameter does not exist.
        };

        /** @brief Return null for the engine material and for instances that are not loaded. */
        [[nodiscard]] const MaterialDesc* find_description(Handle<MaterialInstance> instance) const noexcept;
        [[nodiscard]] ParameterPlace find_parameter(Handle<MaterialInstance> instance, StringId name) const noexcept;
        [[nodiscard]] MaterialTexture* get_texture_slots(Handle<MaterialInstance> instance) noexcept;
        void mark_waiting(Handle<MaterialInstance> handle) noexcept;
        void mark_users_of_changed_textures(Textures& textures) noexcept;
        void destroy_pipelines(MaterialRecord& material) noexcept;

    private:
        rhi::Device&                                          m_device;
        BoundedPool<MaterialRecord, Material>                 m_materials;
        BoundedPool<MaterialInstanceRecord, MaterialInstance> m_instances;
        Array<shaders::scene::Material>                       m_values;   ///< Copy of the table on the GPU.
        Array<MaterialTexture>                                m_textures; ///< TEXTURE_COUNT for each instance.
        Array<u32>                                            m_user_counts;
        Array<Handle<Material>>                               m_parents; ///< Material of each instance by index.
        Array<Handle<MaterialInstance>>                       m_waiting; ///< Changed since the last upload.
        PersistentBuffer                                      m_buffer;
        bool                                                  m_has_sparkles = false;
    };

} // namespace wmoge::render::detail
