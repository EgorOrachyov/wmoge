// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <memory>

namespace wmoge::texture_tools {

    /** @brief Importer and processor of textures. It must outlive the registries. */
    class TextureTypes {
    public:
        TextureTypes();
        ~TextureTypes();

        TextureTypes(const TextureTypes&)            = delete;
        TextureTypes& operator=(const TextureTypes&) = delete;

        /** @brief Return false after reporting a name that is already registered. */
        [[nodiscard]] bool add_to(
            asset_tools::AssetTypeRegistry&   types,
            asset_tools::ImporterRegistry&    importers,
            cooking::ProcessorRegistry&       processors,
            serialization_tools::Diagnostics& diagnostics
        ) const;

    private:
        struct Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace wmoge::texture_tools
