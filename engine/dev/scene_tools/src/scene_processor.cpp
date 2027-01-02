// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_processor_internal.hpp"

#include "light_bake_internal.hpp"
#include "scene_format_internal.hpp"

#include <map>
#include <set>

namespace wmoge::scene_tools::detail {

    using serialization_tools::Diagnostics;
    using serialization_tools::TextFormat;

    namespace {

        /** @brief Return a scene file, or nothing if the asset has another type. */
        [[nodiscard]] std::optional<SceneFile> to_file(const cooking::AssetView* asset, SceneFileKind kind) {
            if (!asset || asset->data.type().name != get_type_name(kind)) {
                return {};
            }

            return SceneFile{
                .id       = asset->id,
                .path     = asset->path,
                .document = &static_cast<const SceneModel*>(asset->model)->document,
            };
        }

        [[nodiscard]] SceneFileKind get_kind(const cooking::AssetView& asset) {
            return static_cast<const SceneModel*>(asset.model)->document.kind;
        }

        /** @brief Declares all files that a compiled file consists of. */
        class FileCollector {
        public:
            explicit FileCollector(cooking::DeclareContext& context) noexcept
                : m_context(context) {}

            /** @brief Declare a file with everything it contains. Return false after reporting a problem. */
            bool add(asset::AssetId id, SceneFileKind kind) {
                if (!m_files.emplace(id, SceneFile{}).second) {
                    return true;
                }

                const cooking::AssetView* const asset = m_context.add_document(id);
                if (!asset) {
                    return false;
                }

                const auto file = to_file(asset, kind);
                if (!file) {
                    constexpr const char* NAMES[] = {"scene", "region", "prefab"};
                    m_context.get_diagnostics()
                        .add(0, {}, std::string(asset->path) + " is not a " + NAMES[static_cast<usize>(kind)]);
                    return false;
                }

                m_files[id] = *file;
                return add_contents(*file->document);
            }

            [[nodiscard]] bool add_contents(const SceneDocument& document) {
                bool is_ok = true;
                for (const RegionEntrySource& region : document.scene.regions) {
                    is_ok = add(asset::AssetId(region.file.uuid()), SceneFileKind::Region) && is_ok;
                }

                for (const std::vector<SceneNode>* nodes : {&document.nodes, &document.on_demand}) {
                    for (const SceneNode& node : *nodes) {
                        is_ok = (!node.prefab() || add(node.prefab(), SceneFileKind::Prefab)) && is_ok;
                    }
                }

                return is_ok;
            }

            [[nodiscard]] std::optional<SceneFile> find(asset::AssetId id, SceneFileKind kind) const {
                const auto it = m_files.find(id);
                return it != m_files.end() && it->second.document && it->second.document->kind == kind
                           ? std::optional(it->second)
                           : std::nullopt;
            }

        private:
            cooking::DeclareContext&            m_context;
            std::map<asset::AssetId, SceneFile> m_files; ///< Without a document if there was a problem.
        };

        /** @brief Collect a prefab and all prefabs inside it. */
        void collect_prefabs(const FileCollector& files, asset::AssetId id, std::set<asset::AssetId>& out_prefabs) {
            const auto file = files.find(id, SceneFileKind::Prefab);
            if (!file || !out_prefabs.insert(id).second) {
                return;
            }

            for (const SceneNode& node : file->document->nodes) {
                if (node.prefab()) {
                    collect_prefabs(files, node.prefab(), out_prefabs);
                }
            }
        }

        void add_assets(const world::EntityDataSource& entities, cooking::CookContext& context) {
            for (const world::ComponentAsset& asset : entities.assets) {
                context.add_dependency(asset::AssetId(asset.id), StringId::from_hash(asset.type), asset.on_demand);
            }
        }

        template<typename Source, typename Function>
        [[nodiscard]] bool compile(cooking::CookContext& context, Function&& function) {
            Source result;
            if (!function(result) || !context.set_description(reflection::ObjectView(result))) {
                return false;
            }

            add_assets(result.entities, context);
            return true;
        }

    } // namespace

    bool SceneProcessor::declare(const cooking::AssetView& asset, cooking::DeclareContext& context) const {
        const SceneFile file = *to_file(&asset, get_kind(asset));
        FileCollector   files(context);
        if (!files.add_contents(*file.document)) {
            return false;
        }

        const SceneFileFinder find_file = [&](asset::AssetId id, SceneFileKind kind) { return files.find(id, kind); };
        for (const SceneNode* const node : find_changed_instances({m_components, find_file}, file)) {
            cooking::DerivedAsset derived{
                .kind = "instance",
                .key  = std::to_string(node->fields.id),
                .type = &schema_tools::description_of<world::PrefabSource>(),
            };

            // The object is compiled without its file, so that other changes there do not affect it.
            SceneDocument document;
            document.kind  = SceneFileKind::Region;
            document.nodes = {*node};
            document.nodes.front().fields.name.clear();
            document.nodes.front().fields.transform = {};
            document.nodes.front().is_static        = false;
            std::string text;
            if (!write_scene(document, file.id, TextFormat::Json, text, context.get_diagnostics())) {
                return false;
            }

            const auto data = std::as_bytes(Span<const char>(text));
            derived.parameters.assign(data.begin(), data.end());
            std::set<asset::AssetId> prefabs;
            collect_prefabs(files, node->prefab(), prefabs);
            derived.inputs.documents.assign(prefabs.begin(), prefabs.end());
            context.add_derived(std::move(derived));
        }

        const auto add_scene  = [&](asset::AssetId id) { return files.add(id, SceneFileKind::Scene); };
        const u64  baker_hash = m_light_baker ? m_light_baker->get_hash() : 0;
        return declare_light_bakes({m_components, find_file}, file, add_scene, baker_hash, context);
    }

    bool SceneProcessor::cook(const cooking::AssetView& asset, cooking::CookContext& context) const {
        const SceneFileFinder find_file = [&](asset::AssetId id, SceneFileKind kind) {
            return to_file(context.find_document(id), kind);
        };
        const CompilerDesc desc{m_components, find_file};
        const SceneFile    file        = *to_file(&asset, get_kind(asset));
        Diagnostics&       diagnostics = context.get_diagnostics();
        switch (file.document->kind) {
            case SceneFileKind::Scene:
                return compile<world::SceneSource>(context, [&](world::SceneSource& scene) {
                    return compile_scene(desc, file, scene, diagnostics);
                });
            case SceneFileKind::Region:
                return compile<world::RegionSource>(context, [&](world::RegionSource& region) {
                    return compile_region(desc, file, region, diagnostics);
                });
            case SceneFileKind::Prefab:
                break;
        }

        return compile<world::PrefabSource>(context, [&](world::PrefabSource& prefab) {
            return compile_prefab(desc, file, prefab, diagnostics);
        });
    }

    bool SceneProcessor::cook_derived(const cooking::DerivedAsset& asset, cooking::CookContext& context) const {
        if (asset.kind == LIGHT_PROBES_KIND || asset.kind == REFLECTION_KIND) {
            return bake_light(asset, context);
        }

        Diagnostics&      diagnostics = context.get_diagnostics();
        const std::string path        = "object " + asset.key;
        const std::string text(reinterpret_cast<const char*>(asset.parameters.data()), asset.parameters.size());
        serialization_tools::Document parsed;
        SceneDocument                 document;
        if (!parsed.parse(path, text, diagnostics)
            || !read_scene(parsed, SceneFileKind::Region, m_components, document, diagnostics)) {
            return false;
        }

        const SceneFileFinder find_file = [&](asset::AssetId id, SceneFileKind kind) {
            return to_file(context.find_document(id), kind);
        };
        const SceneFile file{.id = asset::AssetId(parsed.id()), .path = path, .document = &document};
        return compile<world::PrefabSource>(context, [&](world::PrefabSource& prefab) {
            return compile_instance({m_components, find_file}, file, document.nodes.front(), prefab, diagnostics);
        });
    }

    bool SceneProcessor::bake_light(const cooking::DerivedAsset& asset, cooking::CookContext& context) const {
        if (!m_light_baker) {
            context.report("the baked light is missing or outdated. Bake the scene with wmoge_asset_tool");
            return false;
        }

        LightBakeJobSource            job;
        serialization_tools::Document document;
        const std::string text(reinterpret_cast<const char*>(asset.parameters.data()), asset.parameters.size());
        if (!document.parse("light", text, context.get_diagnostics())
            || !document.read(reflection::ObjectView(job), context.get_diagnostics())) {
            return false;
        }

        return asset.kind == LIGHT_PROBES_KIND ? m_light_baker->bake_probes(job.scene, job.grid, context)
                                               : m_light_baker->bake_reflection(job.scene, job.position, context);
    }

} // namespace wmoge::scene_tools::detail
