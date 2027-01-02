// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_source_internal.hpp"

#include <wmoge/math/geometry.hpp>
#include <wmoge/mesh_tools/mesh_compiler.hpp>
#include <wmoge/render/mesh_data.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::mesh_tools {

    namespace {

        using detail::SourceLod;
        using detail::SourceObject;
        using detail::SourceScene;
        using detail::SourceSurface;
        using render::PackedVertex;
        using render::PackedVertexExtra;
        using render::VertexFormat;

        /** @brief Vertices and indices of one LOD before they are packed. */
        struct Geometry {
            std::vector<Vec3>              positions{};
            std::vector<PackedVertex>      attributes{};
            std::vector<PackedVertexExtra> extras{}; ///< Only for formats that store them.
            std::vector<u32>               indices{};
        };

        /** @brief Return the turn around the up axis after which the model looks along negative Z. */
        [[nodiscard]] Affine3 get_front_turn(FrontAxis front) {
            constexpr Vec2 COS_SIN[] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};

            const Vec2 turn = COS_SIN[static_cast<usize>(front)];
            Affine3    result;
            result.rows[0] = {turn.x, 0.0f, turn.y, 0.0f};
            result.rows[1] = {0.0f, 1.0f, 0.0f, 0.0f};
            result.rows[2] = {-turn.y, 0.0f, turn.x, 0.0f};
            return result;
        }

        [[nodiscard]] Vec3 get_perpendicular(const Vec3& normal) {
            const Vec3 axis = std::abs(normal.x) < 0.9f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
            return math::normalize(math::cross(axis, normal));
        }

        [[nodiscard]] Vec3 normalize_or(const Vec3& value, const Vec3& fallback) {
            const f32 length = math::length(value);
            return std::isfinite(length) && length > 1e-20f ? value * (1.0f / length) : fallback;
        }

        [[nodiscard]] bool is_finite(const Vec3& value) {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        /** @brief Append a surface. Return false if it has invalid positions. */
        [[nodiscard]] bool
        append(const SourceSurface& surface, const Affine3& transform, VertexFormat format, Geometry& geometry) {
            const Vec3 x{transform.rows[0].x, transform.rows[0].y, transform.rows[0].z};
            const Vec3 y{transform.rows[1].x, transform.rows[1].y, transform.rows[1].z};
            const Vec3 z{transform.rows[2].x, transform.rows[2].y, transform.rows[2].z};
            const Vec3 cofactors[] = {math::cross(y, z), math::cross(z, x), math::cross(x, y)};
            const bool is_mirrored = math::dot(x, cofactors[0]) < 0.0f;
            const u32  first       = static_cast<u32>(geometry.positions.size());
            for (usize i = 0; i < surface.positions.size(); ++i) {
                const Vec3 position = math::transform_point(transform, surface.positions[i]);
                if (!is_finite(position)) {
                    return false;
                }

                const Vec3 source_normal = surface.normals.empty() ? Vec3(0.0f, 1.0f, 0.0f) : surface.normals[i];
                const Vec3 turned        = {
                    math::dot(cofactors[0], source_normal),
                    math::dot(cofactors[1], source_normal),
                    math::dot(cofactors[2], source_normal),
                };
                const Vec3 normal  = normalize_or(is_mirrored ? -turned : turned, {0.0f, 1.0f, 0.0f});
                Vec3       tangent = get_perpendicular(normal);
                f32        sign    = 1.0f;
                if (!surface.tangents.empty()) {
                    const Vec3 source = math::transform_vector(transform, surface.tangents[i]);
                    tangent           = normalize_or(source - normal * math::dot(source, normal), tangent);
                    const Vec3 up     = math::transform_vector(transform, surface.bitangents[i]);
                    sign              = math::dot(math::cross(normal, tangent), up) < 0.0f ? -1.0f : 1.0f;
                }

                // The engine counts V from the top of the image.
                const auto get_uv = [i](const std::vector<Vec2>& uvs) {
                    return uvs.empty() ? Vec2() : Vec2(uvs[i].x, 1.0f - uvs[i].y);
                };
                geometry.positions.push_back(position);
                geometry.attributes.push_back({
                    .normal  = render::pack_normal(normal),
                    .tangent = render::pack_tangent({tangent.x, tangent.y, tangent.z, sign}),
                    .uv      = get_uv(surface.uvs),
                });
                if (format == VertexFormat::StaticColorUv2) {
                    PackedVertexExtra extra{.color = 0xFFFF'FFFF, .uv2 = get_uv(surface.uvs2)};
                    if (!surface.colors.empty()) {
                        const Vec4& color    = surface.colors[i];
                        const f32   values[] = {color.x, color.y, color.z, color.w};
                        extra.color          = 0;
                        for (u32 channel = 0; channel < 4; ++channel) {
                            const f32 value = std::clamp(values[channel], 0.0f, 1.0f);
                            extra.color |= static_cast<u32>(value * 255.0f + 0.5f) << (channel * 8);
                        }
                    }

                    geometry.extras.push_back(extra);
                }
            }

            for (usize i = 0; i + 2 < surface.indices.size(); i += 3) {
                const u32 a = first + surface.indices[i];
                const u32 b = first + surface.indices[i + (is_mirrored ? 2 : 1)];
                const u32 c = first + surface.indices[i + (is_mirrored ? 1 : 2)];
                geometry.indices.insert(geometry.indices.end(), {a, b, c});
            }

            return true;
        }

        /** @brief Return how fast the UV changes per meter, averaged over the surface. */
        [[nodiscard]] f32 get_uv_density(const Geometry& geometry, usize first_index) {
            f64 surface_area = 0.0;
            f64 uv_area      = 0.0;
            for (usize i = first_index; i < geometry.indices.size(); i += 3) {
                const u32* const index  = geometry.indices.data() + i;
                const Vec3       origin = geometry.positions[index[0]];
                const Vec3       edge_a = geometry.positions[index[1]] - origin;
                const Vec3       edge_b = geometry.positions[index[2]] - origin;
                const Vec2       uv_a   = geometry.attributes[index[1]].uv - geometry.attributes[index[0]].uv;
                const Vec2       uv_b   = geometry.attributes[index[2]].uv - geometry.attributes[index[0]].uv;
                surface_area += static_cast<f64>(math::length(math::cross(edge_a, edge_b)));
                uv_area += static_cast<f64>(std::abs(uv_a.x * uv_b.y - uv_a.y * uv_b.x));
            }

            return surface_area > 0.0 ? static_cast<f32>(std::sqrt(uv_area / surface_area)) : 0.0f;
        }

        [[nodiscard]] std::vector<byte> pack(const Geometry& geometry, VertexFormat format) {
            const render::GeometryLayout layout = render::get_geometry_layout(
                format,
                static_cast<u32>(geometry.positions.size()),
                static_cast<u32>(geometry.indices.size())
            );
            std::vector<byte> part(layout.size);
            if (layout.size == 0) {
                return part;
            }

            const usize stride = render::get_attribute_size(format);
            std::memcpy(
                part.data() + layout.offsets[0],
                geometry.positions.data(),
                geometry.positions.size() * sizeof(Vec3)
            );
            for (usize i = 0; i < geometry.attributes.size(); ++i) {
                byte* const target = part.data() + layout.offsets[1] + i * stride;
                std::memcpy(target, &geometry.attributes[i], sizeof(PackedVertex));
                if (!geometry.extras.empty()) {
                    std::memcpy(target + sizeof(PackedVertex), &geometry.extras[i], sizeof(PackedVertexExtra));
                }
            }

            std::memcpy(
                part.data() + layout.offsets[2],
                geometry.indices.data(),
                geometry.indices.size() * sizeof(u32)
            );
            return part;
        }

        /** @brief Choose the format and name everything that it leaves out. */
        [[nodiscard]] VertexFormat choose_format(
            const SourceScene&        scene,
            const SourceObject&       object,
            VertexData                wanted,
            std::vector<std::string>& out_warnings
        ) {
            bool has_color = false;
            bool has_uv2   = false;
            bool has_skin  = false;
            for (const SourceLod& lod : object.lods) {
                for (const u32 index : lod.surfaces) {
                    const SourceSurface& surface = scene.surfaces[index];
                    has_color                    = has_color || !surface.colors.empty();
                    has_uv2                      = has_uv2 || !surface.uvs2.empty();
                    has_skin                     = has_skin || surface.has_skin;
                }
            }

            if (has_skin) {
                out_warnings.emplace_back("the skin weights are dropped, because skinned meshes are not supported yet");
            }

            if (wanted == VertexData::StaticColorUv2 || (wanted == VertexData::Auto && (has_color || has_uv2))) {
                return VertexFormat::StaticColorUv2;
            }

            if (has_color) {
                out_warnings.emplace_back("the vertex colors are dropped, because of the setting vertex_data");
            }

            if (has_uv2) {
                out_warnings.emplace_back("the second UV set is dropped, because of the setting vertex_data");
            }

            return VertexFormat::Static;
        }

        /** @brief Return the slot of a material and add it if it is new. */
        [[nodiscard]] u32 find_slot(std::vector<std::string>& slots, const std::string& material) {
            const std::string name = material.empty() ? "default" : material;
            const auto        slot = std::ranges::find(slots, name);
            if (slot != slots.end()) {
                return static_cast<u32>(slot - slots.begin());
            }

            slots.push_back(name);
            return static_cast<u32>(slots.size() - 1);
        }

        [[nodiscard]] bool compile_lod(
            const SourceScene&     scene,
            const SourceLod&       lod,
            const Affine3&         transform,
            render::MeshSource&    desc,
            render::MeshLodSource& out_lod,
            Geometry&              out_geometry,
            std::string&           out_error
        ) {
            std::vector<std::pair<u32, u32>> surfaces; // Slot and surface.
            for (const u32 index : lod.surfaces) {
                if (!scene.surfaces[index].indices.empty()) {
                    surfaces.emplace_back(find_slot(desc.slots, scene.surfaces[index].material), index);
                }
            }

            std::ranges::stable_sort(surfaces, {}, &std::pair<u32, u32>::first);
            for (usize i = 0; i < surfaces.size();) {
                const u32   slot        = surfaces[i].first;
                const usize first_index = out_geometry.indices.size();
                for (; i < surfaces.size() && surfaces[i].first == slot; ++i) {
                    if (!append(scene.surfaces[surfaces[i].second], transform, desc.format, out_geometry)) {
                        out_error = "the object has vertices with invalid positions";
                        return false;
                    }
                }

                out_lod.submeshes.push_back({
                    .first_index = static_cast<u32>(first_index),
                    .index_count = static_cast<u32>(out_geometry.indices.size() - first_index),
                    .slot        = slot,
                    .uv_density  = get_uv_density(out_geometry, first_index),
                });
            }

            if (out_lod.submeshes.empty()) {
                out_error = "the object has a LOD without triangles";
                return false;
            }

            out_lod.vertex_count = static_cast<u32>(out_geometry.positions.size());
            out_lod.index_count  = static_cast<u32>(out_geometry.indices.size());
            return true;
        }

    } // namespace

    MeshFile::MeshFile()
        : m_scene(std::make_unique<SourceScene>()) {}

    MeshFile::~MeshFile() = default;

    bool MeshFile::is_mesh_extension(StringView extension) {
        return extension == "fbx" || extension == "glb" || extension == "gltf" || extension == "obj";
    }

    bool MeshFile::read(Span<const byte> file, StringView extension, std::string& out_error) {
        return detail::read_scene(file, extension, *m_scene, out_error);
    }

    std::vector<std::string> MeshFile::get_names() const {
        std::vector<std::string> names;
        for (const SourceObject& object : m_scene->objects) {
            names.push_back(object.name);
        }

        return names;
    }

    bool MeshFile::compile(
        StringView        name,
        const MeshImport& settings,
        CompiledMesh&     out_mesh,
        std::string&      out_error
    ) const {
        const auto object = std::ranges::find_if(m_scene->objects, [&](const SourceObject& entry) {
            return StringView(entry.name) == name;
        });
        if (object == m_scene->objects.end()) {
            out_error = "the file has no object '" + std::string(name) + "'";
            return false;
        }

        if (object->lods.size() > render::MeshData::MAX_LODS) {
            out_error = "the object has more than 8 LODs";
            return false;
        }

        out_mesh                 = {};
        render::MeshSource& desc = out_mesh.desc;
        desc.format              = choose_format(*m_scene, *object, settings.vertex_data, out_mesh.warnings);

        // All LODs share the pivot of the finest one.
        Affine3 model_from_scene = get_front_turn(settings.front);
        for (Vec4& row : model_from_scene.rows) {
            row = row * settings.scale;
        }

        if (settings.object_pivot) {
            const Vec3 pivot =
                math::transform_vector(model_from_scene, object->lods.front().scene_from_object.get_translation());
            model_from_scene.rows[0].w = -pivot.x;
            model_from_scene.rows[1].w = -pivot.y;
            model_from_scene.rows[2].w = -pivot.z;
        }

        Aabb  bounds;
        f32   screen_size   = 1.0f;
        usize submesh_count = 0;
        for (const SourceLod& lod : object->lods) {
            Geometry              geometry;
            render::MeshLodSource result{.screen_size = screen_size};
            const Affine3         transform = model_from_scene * lod.scene_from_object;
            if (!compile_lod(*m_scene, lod, transform, desc, result, geometry, out_error)) {
                return false;
            }

            std::vector<byte> part = pack(geometry, desc.format);
            if (part.empty()) {
                out_error = "the object has too many vertices or triangles";
                return false;
            }

            for (const Vec3& position : geometry.positions) {
                bounds = math::merge(bounds, position);
            }

            submesh_count += result.submeshes.size();
            screen_size *= settings.lod_reduction;
            desc.lods.push_back(std::move(result));
            out_mesh.parts.insert(out_mesh.parts.begin(), std::move(part));
        }

        if (desc.slots.size() > render::MeshData::MAX_SLOTS || submesh_count > render::MeshData::MAX_SUBMESHES) {
            out_error = "the object has more than 32 materials, or more than 64 parts in all its LODs";
            return false;
        }

        desc.bounds = {.min = bounds.min, .max = bounds.max};
        out_error.clear();
        return true;
    }

} // namespace wmoge::mesh_tools
