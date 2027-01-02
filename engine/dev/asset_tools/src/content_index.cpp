// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset_tools/content_index.hpp>

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/asset_tools/index_file_source.generated.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/serialization_tools/block_file.hpp>

#include <set>

namespace wmoge::asset_tools {

    namespace {

        [[nodiscard]] std::string to_string(const schema::CookedString& text) {
            return std::string(text.begin(), text.end());
        }

        /** @brief Collect the paths of all asset files below a folder. */
        [[nodiscard]] Status collect_files(
            io::FileSystem&           files,
            const AssetTypeRegistry&  types,
            const std::string&        folder,
            std::vector<std::string>& out_paths
        ) {
            std::vector<std::string> folders;
            const Status             status = files.enumerate(folder, [&](const io::FolderEntry& entry) {
                std::string path = folder + "/" + std::string(entry.name);
                if (entry.info.type == io::FileType::Folder) {
                    folders.push_back(std::move(path));
                } else if (types.find_extension(io::get_extension(path))) {
                    out_paths.push_back(std::move(path));
                }
            });
            WG_TRY(status);
            for (const std::string& child : folders) {
                WG_TRY(collect_files(files, types, child, out_paths));
            }

            return {};
        }

        /** @brief Read an asset file and fill in everything that depends on its contents. */
        [[nodiscard]] bool read_entry(
            io::FileSystem&                   files,
            const AssetTypeRegistry&          types,
            ContentEntry&                     entry,
            serialization_tools::Diagnostics& diagnostics
        ) {
            AssetFile file;
            if (!file.read(files, types, entry.path, diagnostics)) {
                return false;
            }

            entry.id     = file.get_id();
            entry.type   = file.get_document().type();
            entry.import = file.get_document().import_info() ? *file.get_document().import_info()
                                                             : serialization_tools::ImportInfo{};
            entry.references.clear();
            // Cooking reports the problems of fields, so that one of them does not hide the asset.
            serialization_tools::Diagnostics ignored;
            if (const AssetFormat* const format = file.get_type().format) {
                format->read(file.get_document(), ignored)->collect_references(entry.references);
            } else if (file.get_document().has_data()) {
                const reflection::OwnedObject object(*file.get_type().description);
                static_cast<void>(file.get_document().read(object.view(), ignored));
                for (const reflection::AssetRef& reference : reflection::collect_asset_refs(object.view())) {
                    entry.references.push_back(asset::AssetId(reference.id));
                }
            }

            return true;
        }

        /** @brief Return a path without its last component. */
        [[nodiscard]] StringView get_folder(StringView path) noexcept {
            const usize slash = path.rfind('/');
            return path.substr(0, slash == StringView::npos ? 0 : slash);
        }

        /**
         * @brief Return a path such as `project:/assets/scenes/hospital/lobby.wgregion` without its content root,
         * because another root can add parts to a scene.
         */
        [[nodiscard]] StringView remove_root(StringView path) noexcept {
            return path.substr(path.find(":/") + 1);
        }

        using SceneFolders = std::set<std::string, std::less<>>;

        /** @brief Return the folder of the scene that contains a path without root, or an empty string. */
        [[nodiscard]] StringView find_scene_folder(const SceneFolders& folders, StringView path) {
            for (StringView folder = get_folder(path); !folder.empty(); folder = get_folder(folder)) {
                if (folders.contains(folder)) {
                    return folder;
                }
            }

            return {};
        }

        /** @brief Report files and references that break the `AssetPlacement` of their type. */
        void check_placement(
            const AssetTypeRegistry&        types,
            const std::vector<std::string>& paths, ///< Also of files with problems.
            const ContentIndex&             index,
            ProblemList&                    out_problems
        ) {
            const auto report = [&](const std::string& path, std::string message) {
                serialization_tools::Diagnostics diagnostics{.file = path, .items = {}};
                diagnostics.add(0, {}, std::move(message));
                out_problems.push_back(std::move(diagnostics));
            };
            const auto get_placement = [&](StringView path) {
                return types.find_extension(io::get_extension(path))->placement;
            };
            const std::string scenes = fmt::format("{}/{}/", ASSETS_FOLDER, SCENES_FOLDER);
            const std::string prefix = "/" + scenes;

            SceneFolders folders;
            for (const std::string& path : paths) {
                if (get_placement(path) != AssetPlacement::Scene) {
                    continue;
                }

                const StringView folder = get_folder(remove_root(path));
                if (folder.starts_with(prefix) && io::get_file_name(path) == SCENE_FILE) {
                    folders.emplace(folder);
                } else {
                    report(path, fmt::format("move the scene to '{}<name of the scene>/{}'", scenes, SCENE_FILE));
                }
            }

            for (const std::string& path : paths) {
                const StringView file = remove_root(path);
                switch (get_placement(path)) {
                    case AssetPlacement::Shared:
                        if (file.starts_with(prefix)) {
                            report(path, fmt::format("only scenes and their parts can be in '{}'", scenes));
                        }

                        break;
                    case AssetPlacement::Scene:
                        if (const StringView outer = find_scene_folder(folders, get_folder(file)); !outer.empty()) {
                            report(
                                path,
                                fmt::format("a scene cannot be inside another one, here '{}'", outer.substr(1))
                            );
                        }

                        break;
                    case AssetPlacement::ScenePart:
                        if (find_scene_folder(folders, file).empty()) {
                            report(path, "the file is part of a scene: move it to the folder of its scene");
                        }

                        break;
                }
            }

            for (const auto& [path, entry] : index.get_entries()) {
                for (const asset::AssetId reference : entry.references) {
                    const ContentEntry* const part = index.find(reference);
                    if (!part || get_placement(part->path) != AssetPlacement::ScenePart) {
                        continue;
                    }

                    const StringView folder = find_scene_folder(folders, remove_root(part->path));
                    if (!folder.empty() && find_scene_folder(folders, remove_root(path)) != folder) {
                        report(path, fmt::format("'{}' can only be used by its own scene", part->path));
                    }
                }
            }
        }

    } // namespace

    void ContentIndex::load(io::FileSystem& files, StringView path) {
        m_entries.clear();
        m_by_id.clear();
        std::vector<byte> data;
        if (!read_file(files, path, data)) {
            return;
        }

        serialization_tools::BlockFile file;
        const auto                     index = file.open<IndexFile>(data);
        if (!index) {
            return;
        }

        for (const IndexEntry& item : index.value()->entries) {
            ContentEntry entry{
                .id            = asset::AssetId(item.id),
                .type          = to_string(item.type),
                .path          = to_string(item.path),
                .size          = item.size,
                .modified_time = item.modified_time,
                .import        = {to_string(item.importer), to_string(item.source), to_string(item.part)},
            };
            for (const Uuid& reference : item.references) {
                entry.references.push_back(asset::AssetId(reference));
            }

            m_entries.emplace(entry.path, std::move(entry));
        }
    }

    Status ContentIndex::save(io::FileSystem& files, StringView path) const {
        IndexFileSource index;
        for (const auto& [entry_path, entry] : m_entries) {
            IndexEntrySource& item = index.entries.emplace_back();
            item.id                = entry.id.uuid();
            item.type              = entry.type;
            item.path              = entry_path;
            item.size              = entry.size;
            item.modified_time     = entry.modified_time;
            item.importer          = entry.import.importer;
            item.source            = entry.import.source;
            item.part              = entry.import.part;
            for (const asset::AssetId reference : entry.references) {
                item.references.push_back(reference.uuid());
            }
        }

        std::vector<byte> file;
        WG_TRY(serialization_tools::build_block_file(reflection::ObjectView(index), file));
        return files.write_file(path, file, io::Durability::Rebuildable);
    }

    bool ContentIndex::scan(
        io::FileSystem&                 files,
        const AssetTypeRegistry&        types,
        const std::vector<std::string>& roots,
        ProblemList&                    out_problems
    ) {
        const usize              problem_count = out_problems.size();
        std::vector<std::string> paths;
        for (const std::string& root : roots) {
            const std::string folder = root + ":/" + std::string(ASSETS_FOLDER);
            const Status      status = collect_files(files, types, folder, paths);
            if (!status && status != StatusCode::NotFound) {
                serialization_tools::Diagnostics diagnostics{.file = folder, .items = {}};
                diagnostics.add(0, {}, fmt::format("cannot read the folder: {}", status));
                out_problems.push_back(std::move(diagnostics));
            }
        }

        std::map<std::string, ContentEntry, std::less<>> entries;
        m_read_count = 0;
        for (const std::string& path : paths) {
            const Result<io::FileInfo> info = files.get_info(path);
            const auto                 old  = m_entries.find(path);
            if (info && old != m_entries.end() && old->second.size == info.value().size
                && old->second.modified_time == info.value().modified_time) {
                entries.insert(m_entries.extract(old));
                continue;
            }

            ContentEntry                     entry{.path = path};
            serialization_tools::Diagnostics diagnostics{.file = path, .items = {}};
            ++m_read_count;
            if (info) {
                entry.size          = info.value().size;
                entry.modified_time = info.value().modified_time;
            }

            if (read_entry(files, types, entry, diagnostics)) {
                entries.emplace(path, std::move(entry));
            } else {
                out_problems.push_back(std::move(diagnostics));
            }
        }

        m_entries = std::move(entries);
        m_by_id.clear();
        for (const auto& [path, entry] : m_entries) {
            const auto [it, is_new] = m_by_id.emplace(entry.id, &entry);
            if (!is_new) {
                serialization_tools::Diagnostics diagnostics{.file = path, .items = {}};
                diagnostics.add(0, "id", "'" + it->second->path + "' has the same ID. Give one of them a new one");
                out_problems.push_back(std::move(diagnostics));
            }
        }

        check_placement(types, paths, *this, out_problems);
        return out_problems.size() == problem_count;
    }

    const ContentEntry* ContentIndex::find(asset::AssetId id) const noexcept {
        const auto it = m_by_id.find(id);
        return it != m_by_id.end() ? it->second : nullptr;
    }

    const ContentEntry* ContentIndex::find_path(StringView path) const noexcept {
        const auto it = m_entries.find(path);
        return it != m_entries.end() ? &it->second : nullptr;
    }

    std::vector<asset::AssetId> ContentIndex::find_users(asset::AssetId id) const {
        std::vector<asset::AssetId> users;
        for (const auto& [path, entry] : m_entries) {
            for (const asset::AssetId reference : entry.references) {
                if (reference == id) {
                    users.push_back(entry.id);
                    break;
                }
            }
        }

        return users;
    }

} // namespace wmoge::asset_tools
