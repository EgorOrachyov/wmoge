// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_format.hpp>
#include <wmoge/scene_tools/scene_document.hpp>

namespace wmoge::scene_tools::detail {

    /** @brief Scene file as seen by the asset pipeline. */
    class SceneModel final : public asset_tools::AssetModel {
    public:
        explicit SceneModel(const ComponentRegistry& components) noexcept
            : m_components(components) {}

        void collect_references(std::vector<asset::AssetId>& out_assets) const override;
        void add_to_key(reflection::KeyBuilder& builder) const override;

        SceneDocument document;

    private:
        const ComponentRegistry& m_components;
    };

    /** @brief Reads scene, region and prefab files. */
    class SceneFormat final : public asset_tools::AssetFormat {
    public:
        SceneFormat(SceneFileKind kind, const ComponentRegistry& components) noexcept
            : m_kind(kind),
              m_components(components) {}

        [[nodiscard]] std::unique_ptr<asset_tools::AssetModel> read(
            const serialization_tools::Document& document,
            serialization_tools::Diagnostics&    diagnostics
        ) const override;

    private:
        SceneFileKind            m_kind;
        const ComponentRegistry& m_components;
    };

} // namespace wmoge::scene_tools::detail
