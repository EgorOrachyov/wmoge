// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/reflection/key_builder.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <memory>
#include <vector>

namespace wmoge::asset_tools {

    /** @brief Contents of an asset file that are more than the fields of one object, such as a scene. */
    class AssetModel {
    public:
        virtual ~AssetModel() = default;

        /** @brief Add every referenced asset, also those used only by the editor. Repetitions are allowed. */
        virtual void collect_references(std::vector<asset::AssetId>& out_assets) const = 0;

        /** @brief Add all values that can affect the cooked result, including current defaults. */
        virtual void add_to_key(reflection::KeyBuilder& builder) const = 0;
    };

    /** @brief Reads the `data` section of asset types that do not simply store the fields of their description. */
    class AssetFormat {
    public:
        virtual ~AssetFormat() = default;

        /** @brief Read everything that is valid and report the rest. Never returns null. */
        [[nodiscard]] virtual std::unique_ptr<AssetModel>
        read(const serialization_tools::Document& document, serialization_tools::Diagnostics& diagnostics) const = 0;
    };

} // namespace wmoge::asset_tools
