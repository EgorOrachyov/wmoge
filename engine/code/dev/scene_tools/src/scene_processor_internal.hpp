// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/scene_tools/scene_compiler.hpp>

namespace wmoge::scene_tools::detail {

    /** @brief Cooks scenes, regions and prefabs. */
    class SceneProcessor final : public cooking::AssetProcessor {
    public:
        explicit SceneProcessor(const ComponentRegistry& components) noexcept
            : m_components(components) {}

        /** @brief Raise it whenever the compiler gives another result for the same file. */
        [[nodiscard]] u32 get_version() const override { return 1; }

        [[nodiscard]] bool declare(const cooking::AssetView& asset, cooking::DeclareContext& context) const override;
        [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override;
        [[nodiscard]] bool
        cook_derived(const cooking::DerivedAsset& asset, cooking::CookContext& context) const override;

    private:
        const ComponentRegistry& m_components;
    };

} // namespace wmoge::scene_tools::detail
