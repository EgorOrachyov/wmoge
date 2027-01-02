// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/asset_tools/content_index.hpp>
#include <wmoge/asset_tools/importer.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/core/checksum.hpp>

#include <map>
#include <memory>
#include <mutex>
#include <optional>

namespace wmoge::cooking {

    /** @brief Asset file with everything read from it. */
    struct LoadedAsset {
        asset_tools::AssetFile                   file;
        std::unique_ptr<reflection::OwnedObject> data;
        std::unique_ptr<reflection::OwnedObject> settings;
        std::optional<reflection::ObjectView>    settings_view;
        std::unique_ptr<asset_tools::AssetModel> model;
        std::optional<AssetView>                 view;       ///< Empty if the file has problems.
        Fingerprint                              contents{}; ///< Hash of all values.
        serialization_tools::Diagnostics         diagnostics;
    };

    /** @brief Reads each asset file once and shares it between the assets that need it. Use it from any thread. */
    class AssetLibrary {
    public:
        AssetLibrary(
            io::FileSystem&                       files,
            const asset_tools::AssetTypeRegistry& types,
            const asset_tools::ImporterRegistry&  importers,
            const asset_tools::ContentIndex&      index
        )
            : m_files(files),
              m_types(types),
              m_importers(importers),
              m_index(index) {}

        /** @brief Return the asset, or null if it does not exist. Its view is empty if it has problems. */
        [[nodiscard]] const LoadedAsset* load(asset::AssetId id);

        /** @brief Move the problems of all files that were read to a list. */
        void take_problems(asset_tools::ProblemList& out_problems);

    private:
        struct Entry {
            std::once_flag once;
            LoadedAsset    asset;
        };

        void read(asset::AssetId id, const std::string& path, LoadedAsset& asset) const;

    private:
        io::FileSystem&                                  m_files;
        const asset_tools::AssetTypeRegistry&            m_types;
        const asset_tools::ImporterRegistry&             m_importers;
        const asset_tools::ContentIndex&                 m_index;
        std::mutex                                       m_mutex; ///< Protects the map, not its entries.
        std::map<asset::AssetId, std::unique_ptr<Entry>> m_entries;
    };

} // namespace wmoge::cooking
