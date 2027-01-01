// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/math/affine.hpp>
#include <wmoge/math/quat.hpp>
#include <wmoge/render/mesh_data.hpp>

#include <vector>

namespace wmoge::render::test {

    [[nodiscard]] inline Affine3 make_translation(const Vec3& offset) {
        return {math::to_mat3(Quat()), offset};
    }

    /** @brief Geometry of one LOD in the format `Static`. */
    struct Shape {
        std::vector<Vec3>         positions;
        std::vector<PackedVertex> vertices;
        std::vector<u32>          indices;
        std::vector<SubmeshData>  submeshes;

        /** @brief Add two triangles that face along cross(u, v). */
        void add_quad(const Vec3& center, const Vec3& u, const Vec3& v) {
            const auto first  = static_cast<u32>(positions.size());
            const Vec3 normal = math::normalize(math::cross(u, v));
            const Vec3 axis   = math::normalize(u);
            for (const Vec2 corner : {Vec2(-1, -1), Vec2(1, -1), Vec2(1, 1), Vec2(-1, 1)}) {
                positions.push_back(center + u * corner.x + v * corner.y);
                vertices.push_back({
                    .normal  = pack_normal(normal),
                    .tangent = pack_tangent({axis.x, axis.y, axis.z, 1.0f}),
                    .uv      = {corner.x * 0.5f + 0.5f, 0.5f - corner.y * 0.5f},
                });
            }

            for (const u32 corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
                indices.push_back(first + corner);
            }
        }

        /** @brief End a submesh with all triangles added since the last one. */
        void end_submesh(u32 slot) {
            const u32 first = submeshes.empty() ? 0 : submeshes.back().first_index + submeshes.back().index_count;
            submeshes.push_back(
                {.first_index = first, .index_count = static_cast<u32>(indices.size()) - first, .slot = slot}
            );
        }

        [[nodiscard]] MeshLodData get_data(f32 screen_size = 1.0f) const {
            return {
                .screen_size = screen_size,
                .positions   = positions,
                .attributes  = std::as_bytes(Span<const PackedVertex>(vertices)),
                .indices     = indices,
                .submeshes   = submeshes,
            };
        }

        [[nodiscard]] Aabb get_bounds() const {
            Aabb bounds;
            for (const Vec3& position : positions) {
                bounds = math::merge(bounds, position);
            }

            return bounds;
        }
    };

    /** @brief Square with an edge length of two in the plane z = 0. It faces along +Z. */
    [[nodiscard]] inline Shape make_quad() {
        Shape shape;
        shape.add_quad({}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        shape.end_submesh(0);
        return shape;
    }

    /** @brief Cube with an edge length of two. */
    [[nodiscard]] inline Shape make_cube() {
        constexpr Vec3 X(1.0f, 0.0f, 0.0f);
        constexpr Vec3 Y(0.0f, 1.0f, 0.0f);
        constexpr Vec3 Z(0.0f, 0.0f, 1.0f);

        Shape shape;
        shape.add_quad(X, Y, Z);
        shape.add_quad(-X, Z, Y);
        shape.add_quad(Y, Z, X);
        shape.add_quad(-Y, X, Z);
        shape.add_quad(Z, X, Y);
        shape.add_quad(-Z, Y, X);
        shape.end_submesh(0);
        return shape;
    }

} // namespace wmoge::render::test
