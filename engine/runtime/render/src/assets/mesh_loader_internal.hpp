// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "geometry_internal.hpp"

#include <wmoge/asset/asset_loader.hpp>

namespace wmoge::render::detail {

    /** @brief Loads `Mesh` assets. The base part holds the coarsest LOD, each level the next finer one. */
    class MeshLoader final : public asset::AssetLoader {
    public:
        explicit MeshLoader(Geometry& geometry) noexcept
            : m_geometry(geometry) {}

        [[nodiscard]] asset::RawHandle reserve(asset::AssetIndex asset) noexcept override;
        [[nodiscard]] Status prepare(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] Result<asset::LoadStep> finish(const asset::LoadContext& load) noexcept override;
        [[nodiscard]] u64 get_memory_size(asset::RawHandle handle) const noexcept override;
        void trim(asset::RawHandle handle, u32 level) noexcept override;
        void unload(asset::RawHandle handle) noexcept override;
        void free_slot(asset::RawHandle handle) noexcept override;

    private:
        Geometry& m_geometry;
    };

} // namespace wmoge::render::detail
