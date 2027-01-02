// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "asset_library_internal.hpp"

#include <wmoge/reflection/key_builder.hpp>

namespace wmoge::cooking {

    const LoadedAsset* AssetLibrary::load(asset::AssetId id) {
        const asset_tools::ContentEntry* const info = m_index.find(id);
        if (!info) {
            return nullptr;
        }

        Entry* entry = nullptr;
        {
            const std::lock_guard   lock(m_mutex);
            std::unique_ptr<Entry>& slot = m_entries[id];
            if (!slot) {
                slot = std::make_unique<Entry>();
            }

            entry = slot.get();
        }

        std::call_once(entry->once, [&] { read(id, info->path, entry->asset); });
        return &entry->asset;
    }

    void AssetLibrary::take_problems(asset_tools::ProblemList& out_problems) {
        const std::lock_guard lock(m_mutex);
        for (auto& [id, entry] : m_entries) {
            if (!entry->asset.diagnostics.empty()) {
                out_problems.push_back(std::move(entry->asset.diagnostics));
            }
        }
    }

    void AssetLibrary::read(asset::AssetId id, const std::string& path, LoadedAsset& asset) const {
        serialization_tools::Diagnostics& diagnostics = asset.diagnostics;
        if (!asset.file.read(m_files, m_types, path, diagnostics)) {
            return;
        }

        if (asset.file.get_id() != id) {
            diagnostics.add(0, "id", "the file changed while it was cooked. Cook again");
            return;
        }

        const serialization_tools::Document& document = asset.file.get_document();
        const asset_tools::AssetType&        type     = asset.file.get_type();
        reflection::KeyBuilder               builder;
        asset.data = std::make_unique<reflection::OwnedObject>(*type.description);
        if (type.format) {
            asset.model = type.format->read(document, diagnostics);
            asset.model->add_to_key(builder);
        } else if (document.has_data() || !document.import_info()) {
            static_cast<void>(document.read(asset.data->view(), diagnostics));
        }

        builder.add(asset.data->view());
        if (const serialization_tools::ImportInfo* const import = document.import_info()) {
            const asset_tools::Importer* const importer = m_importers.find(import->importer);
            if (!importer) {
                diagnostics.add(0, "import.importer", "the importer " + import->importer + " is unknown");
                return;
            }

            builder.add(StringView(import->importer));
            builder.add(StringView(import->source));
            builder.add(StringView(import->part));
            if (const schema_tools::Description* const settings = importer->get_settings_type()) {
                asset.settings = std::make_unique<reflection::OwnedObject>(*settings);
                asset.settings_view.emplace(asset.settings->view());
                static_cast<void>(document.read_import_settings(*asset.settings_view, diagnostics));
                builder.add(*asset.settings_view);
            }
        }

        if (!diagnostics.empty()) {
            return;
        }

        asset.contents = builder.finish();
        asset.view.emplace(
            AssetView{
                .id       = id,
                .path     = asset.file.get_path(),
                .data     = asset.data->view(),
                .model    = asset.model.get(),
                .import   = document.import_info(),
                .settings = asset.settings_view ? &*asset.settings_view : nullptr,
            }
        );
    }

} // namespace wmoge::cooking
