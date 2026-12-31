// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>

namespace wmoge::scene_tools {

    /** @brief Teaches the asset pipeline to read and cook scene files. Must outlive the registries that use it. */
    class SceneTypes {
    public:
        /** @brief Register all components before the first file is read. */
        explicit SceneTypes(const ComponentRegistry& components);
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
