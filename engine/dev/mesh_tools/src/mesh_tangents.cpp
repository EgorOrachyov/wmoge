// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "mesh_source_internal.hpp"

#include <mikktspace.h>

#include <algorithm>
#include <cmath>

namespace wmoge::mesh_tools::detail {

    namespace {

        struct CornerTangent {
            Vec3 tangent{};
            f32  sign = 1.0f;

            [[nodiscard]] bool operator==(const CornerTangent& other) const = default;
        };

        /** @brief Triangles for the library, which returns one tangent for each of their corners. */
        struct TangentInput {
            const SourceSurface*       surface = nullptr;
            std::vector<CornerTangent> corners{};
        };

        [[nodiscard]] TangentInput& get_input(const SMikkTSpaceContext* context) {
            return *static_cast<TangentInput*>(context->m_pUserData);
        }

        [[nodiscard]] u32 get_vertex(const SMikkTSpaceContext* context, int face, int corner) {
            return get_input(context).surface->indices[static_cast<usize>(face) * 3 + static_cast<usize>(corner)];
        }

        void copy(const Vec3& value, float* out_value) {
            out_value[0] = value.x;
            out_value[1] = value.y;
            out_value[2] = value.z;
        }

        [[nodiscard]] bool is_finite(const std::vector<Vec3>& values) {
            return std::ranges::all_of(values, [](const Vec3& value) {
                return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
            });
        }

        [[nodiscard]] bool is_finite(const std::vector<Vec2>& values) {
            return std::ranges::all_of(values, [](const Vec2& value) {
                return std::isfinite(value.x) && std::isfinite(value.y);
            });
        }

        template<typename T>
        void repeat(std::vector<T>& values, u32 index) {
            if (!values.empty()) {
                const T value = values[index];
                values.push_back(value);
            }
        }

        void repeat_vertex(SourceSurface& surface, u32 index) {
            repeat(surface.positions, index);
            repeat(surface.normals, index);
            repeat(surface.uvs, index);
            repeat(surface.uvs2, index);
            repeat(surface.colors, index);
        }

    } // namespace

    void calculate_tangents(SourceSurface& surface) {
        if (surface.indices.empty() || surface.normals.empty() || surface.uvs.empty() || !is_finite(surface.positions)
            || !is_finite(surface.normals) || !is_finite(surface.uvs)) {
            return;
        }

        SMikkTSpaceInterface functions{};
        functions.m_getNumFaces = [](const SMikkTSpaceContext* context) {
            return static_cast<int>(get_input(context).surface->indices.size() / 3);
        };
        functions.m_getNumVerticesOfFace = [](const SMikkTSpaceContext*, int) { return 3; };
        functions.m_getPosition = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
            copy(get_input(context).surface->positions[get_vertex(context, face, corner)], out_value);
        };
        functions.m_getNormal = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
            copy(get_input(context).surface->normals[get_vertex(context, face, corner)], out_value);
        };
        functions.m_getTexCoord = [](const SMikkTSpaceContext* context, float* out_value, int face, int corner) {
            const Vec2& uv = get_input(context).surface->uvs[get_vertex(context, face, corner)];
            out_value[0]   = uv.x;
            out_value[1]   = uv.y;
        };
        functions.m_setTSpaceBasic =
            [](const SMikkTSpaceContext* context, const float* tangent, float sign, int face, int corner) {
                get_input(context).corners[static_cast<usize>(face) * 3 + static_cast<usize>(corner)] = {
                    .tangent = {tangent[0], tangent[1], tangent[2]},
                    .sign    = sign,
                };
            };

        TangentInput input{.surface = &surface, .corners = std::vector<CornerTangent>(surface.indices.size())};
        const SMikkTSpaceContext context{.m_pInterface = &functions, .m_pUserData = &input};
        if (!genTangSpaceDefault(&context)) {
            return; // Only triangles without an area.
        }

        // Corners that share a vertex can have different tangents. All but the first get copies of the vertex.
        constexpr u32              NONE = ~0u;
        std::vector<CornerTangent> tangents(surface.positions.size());
        std::vector<bool>          is_used(surface.positions.size());
        std::vector<u32>           next_copy(surface.positions.size(), NONE);
        for (usize i = 0; i < surface.indices.size(); ++i) {
            const CornerTangent& tangent = input.corners[i];
            u32                  vertex  = surface.indices[i];
            if (!is_used[vertex]) {
                is_used[vertex]  = true;
                tangents[vertex] = tangent;
                continue;
            }

            while (tangents[vertex] != tangent && next_copy[vertex] != NONE) {
                vertex = next_copy[vertex];
            }

            if (tangents[vertex] != tangent) {
                const u32 added   = static_cast<u32>(tangents.size());
                next_copy[vertex] = added;
                repeat_vertex(surface, vertex);
                tangents.push_back(tangent);
                is_used.push_back(true);
                next_copy.push_back(NONE);
                vertex = added;
            }

            surface.indices[i] = vertex;
        }

        surface.tangents.reserve(tangents.size());
        surface.bitangents.reserve(tangents.size());
        for (usize i = 0; i < tangents.size(); ++i) {
            surface.tangents.push_back(tangents[i].tangent);
            surface.bitangents.push_back(math::cross(surface.normals[i], tangents[i].tangent) * tangents[i].sign);
        }
    }

} // namespace wmoge::mesh_tools::detail
