// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "materials_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>

namespace wmoge::render::detail {

    /** @brief Loads `Material` assets. The base part is a shader library, which is needed only to create pipelines. */
    class MaterialLoader final : public asset::AssetLoader {
    public:
        MaterialLoader(Materials& materials, MaterialPasses passes) noexcept
            : m_materials(materials),
              m_passes(passes) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        Materials&     m_materials;
        MaterialPasses m_passes;
    };

    /** @brief Loads `MaterialInstance` assets, which wait for their material. */
    class MaterialInstanceLoader final : public asset::AssetLoader {
    public:
        explicit MaterialInstanceLoader(Materials& materials) noexcept
            : m_materials(materials) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        Materials& m_materials;
    };

} // namespace wmoge::render::detail
