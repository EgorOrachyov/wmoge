// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/scene_tools/light_baker.hpp>
#include <wmoge/scene_tools/scene_compiler.hpp>

namespace wmoge::scene_tools::detail {

    /** @brief Cooks scenes, regions and prefabs. */
    class SceneProcessor final : public cooking::AssetProcessor {
    public:
        SceneProcessor(const ComponentRegistry& components, const LightBaker* light_baker) noexcept
            : m_components(components),
              m_light_baker(light_baker) {}

        /** @brief Raise it whenever the compiler gives another result for the same file. */
        [[nodiscard]] u32 get_version() const override { return 3; }

        [[nodiscard]] bool declare(const cooking::AssetView& asset, cooking::DeclareContext& context) const override;
        [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override;
        [[nodiscard]] bool
        cook_derived(const cooking::DerivedAsset& asset, cooking::CookContext& context) const override;

    private:
        [[nodiscard]] bool bake_light(const cooking::DerivedAsset& asset, cooking::CookContext& context) const;

    private:
        const ComponentRegistry& m_components;
        const LightBaker*        m_light_baker; ///< Null if the program cannot bake.
    };

} // namespace wmoge::scene_tools::detail
