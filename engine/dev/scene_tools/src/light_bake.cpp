// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "light_bake_internal.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/render/light_probes_source.generated.hpp>
#include <wmoge/render/texture_source.generated.hpp>
#include <wmoge/serialization_tools/document.hpp>
#include <wmoge/simulation/components_source.generated.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>

namespace wmoge::scene_tools::detail {

    namespace {

        using reflection::ObjectView;

        constinit LogCategory LOG_SCENE_TOOLS{.name = "scene_tools"};

        constexpr u32 MAX_PROBES = 65'536; ///< Of one volume. Keeps the result small enough to load.

        [[nodiscard]] std::string make_key(const ExpandedNode& node) {
            std::string key;
            for (const u64 id : node.path) {
                key += (key.empty() ? "" : "/") + std::to_string(id);
            }

            return key;
        }

        template<typename Source>
        [[nodiscard]] Source* find_component(ExpandedNode& node) {
            const schema_tools::Description& type = schema_tools::description_of<Source>();
            const auto                       it   = std::ranges::find(node.components, &type, &ExpandedComponent::type);
            return it != node.components.end() ? static_cast<Source*>(it->object->view().data()) : nullptr;
        }

        /** @brief Return the number of a light group, or nothing if the scene does not list it. */
        [[nodiscard]] std::optional<u8>
        find_light_group(const std::vector<std::string>& groups, const std::string& name) {
            if (name.empty()) {
                return u8{0};
            }

            const auto it = std::ranges::find(groups, name);
            return it != groups.end() ? std::optional(static_cast<u8>(it - groups.begin() + 1)) : std::nullopt;
        }

        void add_object(ExpandedNode& node, const std::vector<std::string>& groups, LightBakeSceneSource& scene) {
            const auto* const renderer = find_component<simulation::MeshRendererSource>(node);
            if (!renderer || !renderer->visible || !renderer->mesh) {
                return;
            }

            BakedObjectSource& object = scene.objects.emplace_back();
            object.transform          = node.world;
            object.mesh               = renderer->mesh;
            object.light_group        = find_light_group(groups, renderer->light_group).value_or(u8{0});
            object.materials.assign(std::begin(renderer->materials), std::end(renderer->materials));
            while (!object.materials.empty() && !object.materials.back()) {
                object.materials.pop_back();
            }
        }

        void add_light(ExpandedNode& node, const std::vector<std::string>& groups, LightBakeSceneSource& scene) {
            const auto* const light = find_component<simulation::LightSource>(node);
            if (!light || light->bake == simulation::LightBake::None) {
                return;
            }

            BakedLight& baked   = scene.lights.emplace_back();
            baked.position      = node.world.translation;
            baked.direction     = math::rotate(node.world.rotation, Vec3(0.0f, 0.0f, -1.0f));
            baked.type          = light->type;
            baked.color         = light->color;
            baked.intensity     = light->intensity;
            baked.range         = light->range;
            baked.inner_angle   = light->inner_angle;
            baked.outer_angle   = light->outer_angle;
            baked.source_radius = light->source_radius;
            baked.is_full       = light->bake == simulation::LightBake::Full;
            baked.light_group   = find_light_group(groups, light->light_group).value_or(u8{0});
        }

        /** @brief Expand a file and collect its static objects. Files with problems report them on their own. */
        [[nodiscard]] bool add_file(
            const CompilerDesc&             desc,
            const SceneFile&                file,
            const std::vector<std::string>& groups,
            LightBakeSceneSource&           scene
        ) {
            Diagnostics   problems;
            SceneExpander expander(desc, file, problems);
            if (!expander.expand_file()) {
                return false;
            }

            bool has_unknown_group = false;
            find_unknown_light_groups(expander.get_nodes(), groups, [&](const ExpandedNode&, const std::string&) {
                has_unknown_group = true;
            });
            if (has_unknown_group) {
                return false;
            }

            for (ExpandedNode& node : expander.get_nodes()) {
                if (!node.is_moving) {
                    add_object(node, groups, scene);
                    add_light(node, groups, scene);
                }
            }

            return true;
        }

        [[nodiscard]] bool collect_scene(const CompilerDesc& desc, const SceneFile& file, LightBakeSceneSource& scene) {
            const std::vector<std::string>& groups = file.document->scene.light_groups;
            if (!add_file(desc, file, groups, scene)) {
                return false;
            }

            return std::ranges::all_of(file.document->scene.regions, [&](const RegionEntrySource& entry) {
                const auto region = desc.find_file(asset::AssetId(entry.file.uuid()), SceneFileKind::Region);
                return region && add_file(desc, *region, groups, scene);
            });
        }

        /** @brief Declare an asset with everything that it refers to. */
        [[nodiscard]] bool
        add_asset(asset::AssetId id, cooking::DeclareContext& context, std::set<asset::AssetId>& assets) {
            if (!assets.insert(id).second) {
                return true;
            }

            const cooking::AssetView* const asset = context.add_document(id);
            if (!asset) {
                return false;
            }

            const auto references = reflection::collect_asset_refs(asset->data);
            return std::ranges::all_of(references, [&](const reflection::AssetRef& reference) {
                return reference.editor_only || add_asset(asset::AssetId(reference.id), context, assets);
            });
        }

        [[nodiscard]] bool has_volume(const Vec3& size) noexcept {
            return size.x > 0.0f && size.y > 0.0f && size.z > 0.0f;
        }

        /** @brief Return the error, or null. */
        [[nodiscard]] const char*
        make_grid(const simulation::ProbeVolumeSource& volume, const Transform& placement, ProbeGrid& out_grid) {
            const Vec3 up      = math::rotate(placement.rotation, Vec3(0.0f, 1.0f, 0.0f));
            const Vec3 forward = math::rotate(placement.rotation, Vec3(0.0f, 0.0f, -1.0f));
            if (up.y < 0.9999f) {
                return "a probe volume can only be rotated around the vertical axis";
            }

            if (!has_volume(volume.size)) {
                return "the volume needs a size";
            }

            out_grid.center   = placement.translation;
            out_grid.rotation = std::atan2(-forward.x, -forward.z);
            out_grid.size     = volume.size;
            f64 total         = 1.0;
            for (u32 axis = 0; axis < 3; ++axis) {
                const f32 steps       = std::min(std::round(volume.size[axis] / volume.spacing), 1e6f);
                out_grid.counts[axis] = static_cast<u32>(std::max(steps, 1.0f)) + 1;
                total *= out_grid.counts[axis];
            }

            return total > MAX_PROBES ? "the volume has more than 65536 probes. Increase the spacing or split it"
                                      : nullptr;
        }

    } // namespace

    void find_unknown_light_groups(
        std::vector<ExpandedNode>&                                          nodes,
        const std::vector<std::string>&                                     groups,
        const std::function<void(const ExpandedNode&, const std::string&)>& report
    ) {
        for (ExpandedNode& node : nodes) {
            const auto check = [&](const std::string& name) {
                if (!find_light_group(groups, name)) {
                    report(node, name);
                }
            };
            if (const auto* const renderer = find_component<simulation::MeshRendererSource>(node)) {
                check(renderer->light_group);
            }

            if (const auto* const light = find_component<simulation::LightSource>(node)) {
                check(light->light_group);
            }
        }
    }

    void warn_about_moving_lights(const SceneFile& file, std::vector<ExpandedNode>& nodes) {
        for (ExpandedNode& node : nodes) {
            const auto* const light = find_component<simulation::LightSource>(node);
            if (light && node.is_moving && light->bake != simulation::LightBake::None) {
                WG_LOG_WARNING(
                    LOG_SCENE_TOOLS,
                    "{}:{}: {}: the light is not baked, because its node is not static. Otherwise, set bake to None",
                    file.path,
                    node.line,
                    node.location
                );
            }
        }
    }

    void set_light_bakes(asset::AssetId file, std::vector<ExpandedNode>& nodes) {
        for (ExpandedNode& node : nodes) {
            if (node.is_moving) {
                auto* const light = find_component<simulation::LightSource>(node);
                if (light && light->bake == simulation::LightBake::Full) {
                    light->bake = simulation::LightBake::Indirect;
                }

                continue;
            }

            if (auto* const volume = find_component<simulation::ProbeVolumeSource>(node)) {
                const asset::AssetId id = cooking::make_derived_id(file, LIGHT_PROBES_KIND, make_key(node));
                volume->probes          = schema::AssetRefSource<render::LightProbes>(id.uuid());
            }

            if (auto* const probe = find_component<simulation::ReflectionProbeSource>(node)) {
                const asset::AssetId id = cooking::make_derived_id(file, REFLECTION_KIND, make_key(node));
                probe->cubemap          = schema::AssetRefSource<render::Texture>(id.uuid());
            }
        }
    }

    bool declare_light_bakes(
        const CompilerDesc&                        desc,
        const SceneFile&                           file,
        const std::function<bool(asset::AssetId)>& add_scene,
        u64                                        baker_hash,
        cooking::DeclareContext&                   context
    ) {
        if (file.document->kind == SceneFileKind::Prefab) {
            return true;
        }

        // Cooking the file itself reports its problems with more detail.
        Diagnostics   problems;
        SceneExpander expander(desc, file, problems);
        if (!expander.expand_file()) {
            return true;
        }

        struct Bake {
            const char*                      kind;
            std::string                      key;
            const schema_tools::Description* type;
            ProbeGrid                        grid;
            Vec3                             position;
        };

        std::vector<Bake> bakes;
        Diagnostics&      diagnostics = context.get_diagnostics();
        for (ExpandedNode& node : expander.get_nodes()) {
            const auto* const volume = find_component<simulation::ProbeVolumeSource>(node);
            const auto* const probe  = find_component<simulation::ReflectionProbeSource>(node);
            if (!volume && !probe) {
                continue;
            }

            if (node.is_moving) {
                diagnostics.add(node.line, node.location, "baked light needs a static node");
                continue;
            }

            if (volume) {
                Bake bake{
                    .kind     = LIGHT_PROBES_KIND,
                    .key      = make_key(node),
                    .type     = &schema_tools::description_of<render::LightProbesSource>(),
                    .grid     = {},
                    .position = {},
                };
                if (const char* const error = make_grid(*volume, node.world, bake.grid)) {
                    diagnostics.add(node.line, node.location, error);
                }

                bakes.push_back(std::move(bake));
            }

            if (probe) {
                if (!has_volume(probe->size)) {
                    diagnostics.add(node.line, node.location, "the reflection probe needs a size");
                }

                bakes.push_back({
                    .kind     = REFLECTION_KIND,
                    .key      = make_key(node),
                    .type     = &schema_tools::description_of<render::TextureSource>(),
                    .grid     = {},
                    .position = node.world.translation,
                });
            }
        }

        if (bakes.empty() || !diagnostics.empty()) {
            return diagnostics.empty();
        }

        SceneFile scene = file;
        if (file.document->kind == SceneFileKind::Region) {
            const asset::AssetId scene_id(file.document->region.scene.uuid());
            if (!scene_id) {
                diagnostics.add(0, "scene", "a region with baked light must name its scene");
                return false;
            }

            if (!add_scene(scene_id)) {
                return false;
            }

            scene                 = *desc.find_file(scene_id, SceneFileKind::Scene);
            const auto& regions   = scene.document->scene.regions;
            const auto  is_listed = [&](const RegionEntrySource& entry) { return entry.file.uuid() == file.id.uuid(); };
            if (std::ranges::none_of(regions, is_listed)) {
                diagnostics.add(0, "scene", "the scene does not contain this region");
                return false;
            }
        }

        LightBakeJobSource job;
        job.version = LIGHT_BAKE_VERSION;
        job.baker   = baker_hash;
        if (!collect_scene(desc, scene, job.scene)) {
            diagnostics.add(0, {}, "light cannot be baked, because a file of the scene has problems");
            return false;
        }

        std::set<asset::AssetId> assets;
        for (const reflection::AssetRef& reference : reflection::collect_asset_refs(ObjectView(job.scene))) {
            if (!add_asset(asset::AssetId(reference.id), context, assets)) {
                return false;
            }
        }

        for (const Bake& bake : bakes) {
            job.grid     = bake.grid;
            job.position = bake.position;
            std::string text;
            if (!serialization_tools::write_document(
                    ObjectView(job),
                    {},
                    serialization_tools::TextFormat::Json,
                    text,
                    diagnostics
                )) {
                return false;
            }

            cooking::DerivedAsset derived{.kind = bake.kind, .key = bake.key, .type = bake.type};
            const auto            data = std::as_bytes(Span<const char>(text));
            derived.parameters.assign(data.begin(), data.end());
            derived.inputs.assets.assign(assets.begin(), assets.end());
            context.add_derived(std::move(derived));
        }

        return true;
    }

} // namespace wmoge::scene_tools::detail
