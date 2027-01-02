// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset_tools/importer.hpp>

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/serialization_tools/document.hpp>

#include <algorithm>
#include <map>
#include <set>

namespace wmoge::asset_tools {

    namespace {

        [[nodiscard]] std::string to_lower(StringView text) {
            std::string result(text);
            for (char& symbol : result) {
                symbol = symbol >= 'A' && symbol <= 'Z' ? static_cast<char>(symbol - 'A' + 'a') : symbol;
            }

            return result;
        }

        /** @brief Asset file that is ready to be written. */
        struct NewFile {
            std::string path;
            std::string text;
        };

    } // namespace

    bool ImporterRegistry::add(const Importer& importer, serialization_tools::Diagnostics& diagnostics) {
        if (find(importer.get_name())) {
            diagnostics.add(0, {}, "the importer " + std::string(importer.get_name()) + " is registered twice");
            return false;
        }

        m_importers.push_back(&importer);
        return true;
    }

    const Importer* ImporterRegistry::find(StringView name) const noexcept {
        const auto it =
            std::ranges::find_if(m_importers, [&](const Importer* importer) { return importer->get_name() == name; });
        return it != m_importers.end() ? *it : nullptr;
    }

    const Importer* ImporterRegistry::find_extension(StringView extension) const noexcept {
        const std::string lower = to_lower(extension);
        const auto        it =
            std::ranges::find_if(m_importers, [&](const Importer* importer) { return importer->can_import(lower); });
        return it != m_importers.end() ? *it : nullptr;
    }

    bool import_source(
        io::FileSystem&                   files,
        const AssetTypeRegistry&          types,
        const ImporterRegistry&           importers,
        const ContentIndex&               index,
        const ImportRequest&              request,
        ImportResult&                     out_result,
        serialization_tools::Diagnostics& diagnostics
    ) {
        out_result                     = {};
        const std::string path         = request.root + ":/" + request.source;
        diagnostics.file               = path;
        const auto            report   = [&](std::string message) { diagnostics.add(0, {}, std::move(message)); };
        const Importer* const importer = request.importer.empty() ? importers.find_extension(io::get_extension(path))
                                                                  : importers.find(request.importer);
        if (!importer) {
            report("no importer reads this file");
            return false;
        }

        std::vector<byte> source;
        if (const Status status = read_file(files, path, source); !status) {
            report(fmt::format("cannot read the file: {}", status));
            return false;
        }

        std::vector<ImportedPart> parts;
        if (!importer->inspect(source, io::get_file_name(path), parts, diagnostics)) {
            return false;
        }

        // Assets of earlier imports keep their files, wherever they were moved to.
        const std::string                  assets = request.root + ":/" + std::string(ASSETS_FOLDER) + "/";
        std::map<std::string, std::string> existing;
        for (const auto& [asset_path, entry] : index.get_entries()) {
            if (entry.import.importer == importer->get_name() && entry.import.source == request.source
                && asset_path.starts_with(assets)) {
                existing.emplace(entry.import.part, asset_path);
            }
        }

        std::set<std::string> names;
        std::vector<NewFile>  new_files;
        for (const ImportedPart& part : parts) {
            if (!names.insert(part.part).second) {
                report("the source has several objects named '" + part.part + "'");
                continue;
            }

            if (const auto it = existing.find(part.part); it != existing.end()) {
                out_result.kept.push_back(it->second);
                continue;
            }

            const AssetType* const type = types.find(part.type);
            if (!type) {
                report("the asset type " + part.type + " is unknown");
                continue;
            }

            NewFile file;
            file.path =
                assets + (request.folder.empty() ? "" : request.folder + "/") + part.name + "." + type->extension;
            const bool is_used =
                std::ranges::any_of(new_files, [&](const NewFile& other) { return other.path == file.path; });
            if (!io::is_valid_path(file.path)) {
                report("'" + file.path + "' is not a valid path");
            } else if (is_used || files.get_info(file.path)) {
                report("'" + file.path + "' already exists");
            }

            const serialization_tools::ImportInfo import{
                .importer = std::string(importer->get_name()),
                .source   = request.source,
                .part     = part.part,
            };
            serialization_tools::DocumentContent content{
                .type     = part.type,
                .id       = generate_asset_id().uuid(),
                .import   = &import,
                .settings = importer->get_settings_type() ? request.settings : nullptr,
            };
            const auto view = part.data ? part.data->view() : reflection::ObjectView(nullptr, *type->description);
            if (part.data) {
                content.data = &view;
            }

            if (serialization_tools::write_document(
                    content,
                    serialization_tools::TextFormat::Yaml,
                    file.text,
                    diagnostics
                )) {
                new_files.push_back(std::move(file));
            }
        }

        if (!diagnostics.empty()) {
            return false;
        }

        for (const auto& [part, asset_path] : existing) {
            if (!names.contains(part)) {
                out_result.missing.push_back(asset_path);
            }
        }

        for (const NewFile& file : new_files) {
            const Span<const char> text(file.text);
            if (const Status status = files.write_file(file.path, std::as_bytes(text)); !status) {
                report(fmt::format("cannot write '{}': {}", file.path, status));
                return false;
            }

            out_result.created.push_back(file.path);
        }

        return true;
    }

} // namespace wmoge::asset_tools
