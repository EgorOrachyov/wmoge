// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/content_cooker.hpp>

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/cooking/roots_file_source.generated.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/serialization_tools/document.hpp>

namespace wmoge::cooking {

    namespace {

        using serialization_tools::Diagnostics;

        /** @brief Report a local file that could not be saved. */
        void report_save(const std::string& path, Status status, asset_tools::ProblemList& problems) {
            if (!status) {
                Diagnostics diagnostics{.file = path, .items = {}};
                diagnostics.add(0, {}, fmt::format("cannot write the file: {}", status));
                problems.push_back(std::move(diagnostics));
            }
        }

        [[nodiscard]] bool read_roots(
            const ContentCookDesc&           desc,
            const asset_tools::ContentIndex& index,
            std::vector<asset::AssetId>&     out_assets,
            std::vector<ddc::PublicName>&    out_names,
            Diagnostics&                     diagnostics
        ) {
            const std::string folder = desc.content_roots[0] + ":/" + std::string(asset_tools::ASSETS_FOLDER) + "/";
            const auto        add    = [&](const std::string& field, const std::string& asset_path, std::string name) {
                const bool                             is_complete = asset_path.find(":/") != std::string::npos;
                const asset_tools::ContentEntry* const entry =
                    index.find_path(is_complete ? asset_path : folder + asset_path);
                if (!entry) {
                    diagnostics.add(0, field, "the asset '" + asset_path + "' does not exist or has problems");
                    return;
                }

                out_assets.push_back(entry->id);
                if (!name.empty()) {
                    out_names.push_back({std::move(name), entry->id});
                }
            };
            const auto add_scene = [&](const std::string& field, const std::string& scene) {
                const bool is_complete = scene.find(":/") != std::string::npos;
                add(field,
                    fmt::format(
                        "{}{}{}/{}",
                        is_complete ? "" : asset_tools::SCENES_FOLDER,
                        is_complete ? "" : "/",
                        scene,
                        asset_tools::SCENE_FILE
                    ),
                    scene);
            };
            if (!desc.scenes.empty()) {
                for (const std::string& scene : desc.scenes) {
                    add_scene({}, scene);
                }

                return diagnostics.empty();
            }

            const std::string path = folder + desc.roots_file;
            diagnostics.file       = path;
            std::vector<byte> data;
            if (const Status status = asset_tools::read_file(desc.files, path, data); !status) {
                diagnostics.add(0, {}, fmt::format("cannot read the file: {}", status));
                return false;
            }

            RootsFileSource              roots;
            const reflection::ObjectView view(roots);
            const std::string            text(reinterpret_cast<const char*>(data.data()), data.size());
            static_cast<void>(serialization_tools::read_plain_document(path, text, view, diagnostics));
            for (usize i = 0; i < roots.scenes.size(); ++i) {
                add_scene(fmt::format("scenes[{}]", i), roots.scenes[i]);
            }

            for (usize i = 0; i < roots.assets.size(); ++i) {
                add(fmt::format("assets[{}].path", i), roots.assets[i].path, roots.assets[i].name);
            }

            return diagnostics.empty();
        }

    } // namespace

    std::string get_cache_path(StringView content_root, StringView name) {
        return std::string(content_root) + ":/.wmoge/cache/assets/" + std::string(name);
    }

    bool update_index(
        io::FileSystem&                       files,
        const asset_tools::AssetTypeRegistry& types,
        const std::vector<std::string>&       content_roots,
        asset_tools::ContentIndex&            out_index,
        asset_tools::ProblemList&             out_problems
    ) {
        WG_VERIFY(!content_roots.empty());
        const std::string path = get_cache_path(content_roots[0], "content_index");
        out_index.load(files, path);
        const usize problem_count = out_problems.size();
        static_cast<void>(out_index.scan(files, types, content_roots, out_problems));
        report_save(path, out_index.save(files, path), out_problems);
        return out_problems.size() == problem_count;
    }

    bool
    cook_content(const ContentCookDesc& desc, ContentCookResult& out_result, asset_tools::ProblemList& out_problems) {
        out_result                = {};
        const usize problem_count = out_problems.size();
        // Continue after problems, so that one run reports those of all files.
        asset_tools::ContentIndex index;
        static_cast<void>(update_index(desc.files, desc.types, desc.content_roots, index, out_problems));

        std::vector<asset::AssetId> roots;
        Diagnostics                 diagnostics;
        if (!read_roots(desc, index, roots, out_result.names, diagnostics)) {
            out_problems.push_back(std::move(diagnostics));
        }

        const std::string hashes_path = get_cache_path(desc.content_roots[0], "file_hashes");
        const ddc::Cache  cache(desc.files, get_cache_path(desc.content_roots[0], "data"));
        ddc::FileHashes   hashes(desc.files);
        hashes.load(hashes_path);
        const CookerDesc cooker{
            .files        = desc.files,
            .jobs         = desc.jobs,
            .types        = desc.types,
            .importers    = desc.importers,
            .processors   = desc.processors,
            .index        = index,
            .cache        = cache,
            .hashes       = hashes,
            .target       = desc.target,
            .check_blocks = desc.check_blocks,
            .gpu          = desc.gpu,
        };
        static_cast<void>(cook_assets(cooker, roots, out_result.assets, out_problems));
        report_save(hashes_path, hashes.save(hashes_path), out_problems);
        return out_problems.size() == problem_count;
    }

} // namespace wmoge::cooking
