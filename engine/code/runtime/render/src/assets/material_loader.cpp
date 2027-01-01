// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "material_loader_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    namespace {

        [[nodiscard]] Handle<Material> get_material(asset::RawHandle handle) noexcept {
            return asset::to_handle<Material>(handle);
        }

        [[nodiscard]] Handle<MaterialInstance> get_instance(asset::RawHandle handle) noexcept {
            return asset::to_handle<MaterialInstance>(handle);
        }

        /** @brief Return whether all values fit in front of the values that the engine adds. */
        [[nodiscard]] bool is_valid_material(const MaterialDesc& desc) noexcept {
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

    } // namespace

    asset::RawHandle MaterialLoader::reserve(asset::AssetIndex) noexcept {
        return asset::to_raw_handle(m_materials.reserve_material());
    }

    Status MaterialLoader::prepare(const asset::LoadContext& load) noexcept {
        WG_PROFILE_SCOPE("MaterialLoader::prepare");
        const auto& desc = load.get_description<MaterialDesc>();
        if (load.level != 0 || !is_valid_material(desc)) {
            return StatusCode::CorruptData;
        }

        const auto library = shader::ShaderLibrary::open(load.part);
        WG_TRY(library.status());
        return m_materials.create_pipelines(
            get_material(load.handle),
            {.blend = desc.blend, .shading = desc.shading, .two_sided = desc.two_sided},
            library.value(),
            m_passes
        );
    }

    Result<asset::LoadStep> MaterialLoader::finish(const asset::LoadContext& load) noexcept {
        m_materials.open_material(get_material(load.handle), load.get_description<MaterialDesc>());
        return asset::LoadStep::Done;
    }

    u64 MaterialLoader::get_memory_size(asset::RawHandle) const noexcept {
        return 0; // The driver does not report the size of pipelines.
    }

    void MaterialLoader::trim(asset::RawHandle, u32) noexcept {}

    void MaterialLoader::unload(asset::RawHandle handle) noexcept {
        m_materials.close_material(get_material(handle));
    }

    void MaterialLoader::free_slot(asset::RawHandle handle) noexcept {
        m_materials.destroy_material(get_material(handle));
    }

    asset::RawHandle MaterialInstanceLoader::reserve(asset::AssetIndex) noexcept {
        return asset::to_raw_handle(m_materials.reserve_instance());
    }

    Status MaterialInstanceLoader::prepare(const asset::LoadContext&) noexcept {
        return StatusCode::Ok;
    }

    Result<asset::LoadStep> MaterialInstanceLoader::finish(const asset::LoadContext& load) noexcept {
        const auto&                    desc     = load.get_description<MaterialInstanceDesc>();
        const Handle<MaterialInstance> instance = get_instance(load.handle);
        if (!desc.parent.handle()) {
            return StatusCode::CorruptData;
        }

        // Assets load in any order. If the material fails, this load ends as well.
        if (m_materials.get(desc.parent.handle()).desc == nullptr) {
            return asset::LoadStep::Pending;
        }

        m_materials.open_instance(instance, desc.parent.handle());
        for (const ParameterOverride& changed : desc.parameters) {
            WG_TRY(m_materials.set_parameter(instance, changed.name, changed.value.view()));
        }

        for (const TextureOverride& changed : desc.textures) {
            WG_TRY(m_materials.set_texture(instance, changed.name, changed.texture.handle()));
        }

        if (desc.cutout_texture.handle()) {
            m_materials.set_cutout_texture(instance, desc.cutout_texture.handle());
        }

        return asset::LoadStep::Done;
    }

    u64 MaterialInstanceLoader::get_memory_size(asset::RawHandle) const noexcept {
        return sizeof(MaterialValues);
    }

    void MaterialInstanceLoader::trim(asset::RawHandle, u32) noexcept {}

    void MaterialInstanceLoader::unload(asset::RawHandle handle) noexcept {
        m_materials.close_instance(get_instance(handle));
    }

    void MaterialInstanceLoader::free_slot(asset::RawHandle handle) noexcept {
        m_materials.destroy_instance(get_instance(handle));
    }

} // namespace wmoge::render::detail
