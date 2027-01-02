// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset_tools/asset_type_registry.hpp>

#include <algorithm>

namespace wmoge::asset_tools {

    bool AssetTypeRegistry::add(
        std::string                       extension,
        const schema_tools::Description&  description,
        serialization_tools::Diagnostics& diagnostics,
        const AssetFormat*                format,
        AssetPlacement                    placement
    ) {
        const std::string name(description.name);
        if (find(name)) {
            diagnostics.add(0, {}, "the asset type " + name + " is registered twice");
            return false;
        }

        if (const AssetType* const other = find_extension(extension)) {
            const std::string other_name(other->description->name);
            diagnostics.add(0, {}, name + " and " + other_name + " use the same extension ." + extension);
            return false;
        }

        m_types.push_back({std::move(extension), &description, format, placement});
        return true;
    }

    const AssetType* AssetTypeRegistry::find(StringView name) const noexcept {
        const auto it =
            std::ranges::find_if(m_types, [&](const AssetType& type) { return type.description->name == name; });
        return it != m_types.end() ? &*it : nullptr;
    }

    const AssetType* AssetTypeRegistry::find_extension(StringView extension) const noexcept {
        const auto it =
            std::ranges::find_if(m_types, [&](const AssetType& type) { return type.extension == extension; });
        return it != m_types.end() ? &*it : nullptr;
    }

} // namespace wmoge::asset_tools
