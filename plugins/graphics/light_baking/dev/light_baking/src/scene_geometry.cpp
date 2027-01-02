// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "scene_geometry_internal.hpp"

#include <wmoge/core/format.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/render/mesh_data.hpp>
#include <wmoge/schema/schema.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace wmoge::light_baking::detail {

    namespace {

        constexpr f32 PI            = 3.14159265f;
        constexpr f32 VIEW_DISTANCE = 3.0f; ///< Meters. Probes need no more detail than a camera there.
        constexpr f32 VIEW_HEIGHT   = 1.15f * VIEW_DISTANCE; ///< Visible at this distance with 60 degrees.

        /** @brief Read-only view of a cooked mesh. */
        struct CookedMesh {
            std::vector<std::vector<byte>> pieces{};
            const render::MeshDesc*        desc = nullptr;
        };

        [[nodiscard]] bool read_mesh(asset::AssetId id, cooking::CookContext& context, CookedMesh& out_mesh) {
            if (!context.read_asset(id, out_mesh.pieces)) {
                return false;
            }

            const auto desc = schema::open_block<render::MeshDesc>(out_mesh.pieces.front());
            if (!desc || desc.value()->lods.count == 0 || out_mesh.pieces.size() != desc.value()->lods.count + 1) {
                context.report(fmt::format("the mesh {} is damaged", id.uuid()));
                return false;
            }

            out_mesh.desc = desc.value();
            return true;
        }

        [[nodiscard]] usize select_lod(const render::MeshDesc& mesh, const Transform& transform) {
            const Vec3 size    = (mesh.bounds.max - mesh.bounds.min) * transform.scale;
            const f32  visible = math::length(size) / VIEW_HEIGHT;
            usize      lod     = 0;
            while (lod + 1 < mesh.lods.count && visible < mesh.lods.view()[lod + 1].screen_size) {
                ++lod;
            }

            return lod;
        }

        /** @brief Add one LOD of a mesh. Tiles are indices of materials, or MISSING. */
        class TriangleWriter {
        public:
            static constexpr u32 MISSING = ~0u;

            explicit TriangleWriter(SceneGeometry& geometry)
                : m_geometry(geometry) {}

            [[nodiscard]] bool
            add(const CookedMesh& mesh, const scene_tools::BakedObjectSource& object, const std::vector<u32>& tiles) {
                const usize              lod_index = select_lod(*mesh.desc, object.transform);
                const render::MeshLod&   lod       = mesh.desc->lods.view()[lod_index];
                const std::vector<byte>& part      = mesh.pieces[mesh.desc->lods.count - lod_index];
                const auto layout = render::get_geometry_layout(mesh.desc->format, lod.vertex_count, lod.index_count);
                if (layout.size == 0 || part.size() < layout.size) {
                    return false;
                }

                const auto get_offset = [&](render::GeometryStream stream) {
                    return layout.offsets[static_cast<usize>(stream)];
                };
                const byte* const positions   = part.data() + get_offset(render::GeometryStream::Positions);
                const byte* const attributes  = part.data() + get_offset(render::GeometryStream::Attributes);
                const byte* const indices     = part.data() + get_offset(render::GeometryStream::Indices);
                const u32         stride      = render::get_attribute_size(mesh.desc->format);
                const Affine3     transform   = math::to_affine(object.transform);
                const Vec3&       scale       = object.transform.scale;
                const bool        is_mirrored = scale.x * scale.y * scale.z < 0.0f;
                for (const render::SubMesh& submesh : lod.submeshes) {
                    const u32 tile = submesh.slot < tiles.size() ? tiles[submesh.slot] : MISSING;
                    if (tile == MISSING) {
                        continue; // The renderer does not draw it either.
                    }

                    for (u32 i = 0; i + 2 < submesh.index_count; i += 3) {
                        Vec3 corners[3];
                        Vec2 uvs[3];
                        for (u32 corner = 0; corner < 3; ++corner) {
                            u32        index = 0;
                            const u32  place = is_mirrored && corner > 0 ? 3 - corner : corner;
                            const auto first = usize{submesh.first_index} + i + place;
                            if (first >= lod.index_count) {
                                return false;
                            }

                            std::memcpy(&index, indices + first * sizeof(u32), sizeof(u32));
                            if (index >= lod.vertex_count) {
                                return false;
                            }

                            render::PackedVertex vertex;
                            Vec3                 position;
                            std::memcpy(&position, positions + usize{index} * sizeof(Vec3), sizeof(Vec3));
                            std::memcpy(&vertex, attributes + usize{index} * stride, sizeof(vertex));
                            corners[corner] = math::transform_point(transform, position);
                            uvs[corner]     = vertex.uv;
                        }

                        const Vec3 edge_a = corners[1] - corners[0];
                        const Vec3 edge_b = corners[2] - corners[0];
                        if (math::length_squared(math::cross(edge_a, edge_b)) < 1e-16f) {
                            continue;
                        }

                        BvhTriangle& triangle = m_geometry.triangles.emplace_back();
                        triangle.corner       = corners[0];
                        triangle.edge_a       = edge_a;
                        triangle.edge_b       = edge_b;
                        triangle.tile         = tile;
                        triangle.light_group  = object.light_group;
                        triangle.uv_a         = uvs[0];
                        triangle.uv_b         = uvs[1];
                        triangle.uv_c         = uvs[2];
                    }
                }

                return true;
            }

        private:
            SceneGeometry& m_geometry;
        };

    } // namespace

    bool collect_geometry(
        const scene_tools::LightBakeSceneSource& scene,
        cooking::CookContext&                    context,
        SceneGeometry&                           out_geometry
    ) {
        std::map<asset::AssetId, u32> tiles;

        // Read each mesh once without keeping all of them in memory.
        std::map<asset::AssetId, std::vector<const scene_tools::BakedObjectSource*>> meshes;
        for (const scene_tools::BakedObjectSource& object : scene.objects) {
            meshes[asset::AssetId(object.mesh.uuid())].push_back(&object);
        }

        TriangleWriter writer(out_geometry);
        for (const auto& [id, objects] : meshes) {
            CookedMesh mesh;
            if (!read_mesh(id, context, mesh)) {
                return false;
            }

            for (const scene_tools::BakedObjectSource* const object : objects) {
                std::vector<u32> object_tiles;
                for (const auto& material : object->materials) {
                    if (!material) {
                        object_tiles.push_back(TriangleWriter::MISSING);
                        continue;
                    }

                    const asset::AssetId material_id(material.uuid());
                    const auto [it, is_new] = tiles.try_emplace(material_id, static_cast<u32>(tiles.size()));
                    if (is_new) {
                        out_geometry.materials.push_back(material_id);
                    }

                    object_tiles.push_back(it->second);
                }

                if (!writer.add(mesh, *object, object_tiles)) {
                    context.report(fmt::format("the mesh {} is damaged", id.uuid()));
                    return false;
                }
            }
        }

        return true;
    }

    std::vector<shaders::trace::BakeLight>
    collect_lights(const scene_tools::LightBakeSceneSource& scene, u32& out_full_light_count) {
        std::vector<shaders::trace::BakeLight> lights;
        for (const scene_tools::BakedLight& source : scene.lights) {
            // Lumens become candela as in the renderer. The sun is given in lux.
            const f32                  scale = source.type == simulation::LightType::Directional ? 1.0f
                                               : source.type == simulation::LightType::Point     ? 1.0f / (4.0f * PI)
                                                                                                 : 1.0f / PI;
            shaders::trace::BakeLight& light = lights.emplace_back();
            light.position                   = source.position;
            light.direction                  = math::normalize(source.direction);
            light.intensity     = Vec3(source.color.r, source.color.g, source.color.b) * (source.intensity * scale);
            light.range         = source.type == simulation::LightType::Directional ? 0.0f : source.range;
            light.source_radius = source.source_radius;
            light.light_group   = source.light_group;
            light.cone_offset   = 1.0f;
            light.is_full       = source.is_full ? 1 : 0;
            if (source.type == simulation::LightType::Spot) {
                const f32 outer   = std::cos(source.outer_angle);
                light.cone_scale  = 1.0f / std::max(std::cos(source.inner_angle) - outer, 1e-3f);
                light.cone_offset = -outer * light.cone_scale;
            }
        }

        const auto first_other =
            std::ranges::stable_partition(lights, [](const auto& light) { return light.is_full != 0; }).begin();
        out_full_light_count = static_cast<u32>(first_other - lights.begin());
        return lights;
    }

} // namespace wmoge::light_baking::detail
