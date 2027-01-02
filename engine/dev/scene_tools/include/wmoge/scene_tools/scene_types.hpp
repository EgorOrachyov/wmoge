// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/scene_tools/light_baker.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>

namespace wmoge::scene_tools {

    /** @brief Teaches the asset pipeline to read and cook scene files. Must outlive the registries that use it. */
    class SceneTypes {
    public:
        /**
         * @param components Register all of them before the first file is read.
         * @param light_baker Calculates baked light. Without it, results that are not in the cache are an error.
         */
        explicit SceneTypes(const ComponentRegistry& components, const LightBaker* light_baker = nullptr);
        ~SceneTypes();

        SceneTypes(const SceneTypes&)            = delete;
        SceneTypes& operator=(const SceneTypes&) = delete;

        /** @brief Register `.wgscene`, `.wgregion` and `.wgprefab`. Return false after reporting a conflict. */
        [[nodiscard]] bool add_to(
            asset_tools::AssetTypeRegistry&   types,
            cooking::ProcessorRegistry&       processors,
            serialization_tools::Diagnostics& diagnostics
        ) const;

    private:
        struct Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace wmoge::scene_tools
