// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_format.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/schema_tools/description.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <string>
#include <vector>

namespace wmoge::asset_tools {

    /** @brief Editable asset type with the extension of its files. */
    struct AssetType {
        std::string                      extension{}; ///< Without a period, such as `wgtexture`.
        const schema_tools::Description* description = nullptr;
        const AssetFormat*               format      = nullptr; ///< Null if `data` holds the fields of the type.
    };

    /** @brief Asset types of the engine and all plugins. Register before other threads use it. */
    class AssetTypeRegistry {
    public:
        /** @brief Return false and report a type or extension that is already registered. */
        [[nodiscard]] bool add(
            std::string                       extension,
            const schema_tools::Description&  description,
            serialization_tools::Diagnostics& diagnostics,
            const AssetFormat*                format = nullptr ///< Must outlive the registry.
        );

        /** @brief Register the editable form of an asset, such as `TextureSource`. */
        template<typename Source>
        [[nodiscard]] bool
        add(std::string extension, serialization_tools::Diagnostics& diagnostics, const AssetFormat* format = nullptr) {
            return add(std::move(extension), schema_tools::description_of<Source>(), diagnostics, format);
        }

        /** @brief Return the type with this full schema name, or null. */
        [[nodiscard]] const AssetType* find(StringView name) const noexcept;
        [[nodiscard]] const AssetType* find_extension(StringView extension) const noexcept;

    private:
        std::vector<AssetType> m_types;
    };

} // namespace wmoge::asset_tools
