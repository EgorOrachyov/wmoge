// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/color.hpp>
#include <wmoge/math/geometry.hpp>
#include <wmoge/math/vec.hpp>
#include <wmoge/render/mesh.generated.hpp>

namespace wmoge::render {

    /** @brief Attributes of one vertex as the GPU stores them. */
    struct PackedVertex {
        u32  normal  = 0; ///< Octahedral, 16 bits per axis.
        u32  tangent = 0; ///< Like the normal. The lowest bit is set if the bitangent is mirrored.
        Vec2 uv;
    };

    /** @brief Follows PackedVertex in the format StaticColorUv2. */
    struct PackedVertexExtra {
        u32  color = 0xFFFF'FFFF; ///< Linear RGBA, 8 bits each.
        Vec2 uv2;
    };

    static_assert(sizeof(PackedVertex) == 16 && sizeof(PackedVertexExtra) == 12);

    /** @brief Pack a unit vector. */
    [[nodiscard]] WG_ENGINE_API u32 pack_normal(const Vec3& normal) noexcept;

    /** @brief Pack a unit tangent. A negative w mirrors the bitangent. */
    [[nodiscard]] WG_ENGINE_API u32 pack_tangent(const Vec4& tangent) noexcept;

    /** @brief Return the bytes of the attributes of one vertex. */
    [[nodiscard]] constexpr u32 get_attribute_size(VertexFormat format) noexcept {
        return format == VertexFormat::StaticColorUv2 ? sizeof(PackedVertex) + sizeof(PackedVertexExtra)
                                                      : sizeof(PackedVertex);
    }

    /** @brief Part of a LOD that uses one material slot. */
    struct SubmeshData {
        u32 first_index = 0;
        u32 index_count = 0;
        u32 slot        = 0;
    };

    /** @brief Geometry of one level of detail. Triangles wind counterclockwise. */
    struct MeshLodData {
        f32                     screen_size = 1.0f; ///< Use this LOD below this part of the image height.
        Span<const Vec3>        positions;
        Span<const byte>        attributes; ///< PackedVertex, followed by PackedVertexExtra if the format has it.
        Span<const u32>         indices;    ///< Relative to the vertices of this LOD.
        Span<const SubmeshData> submeshes;
    };

    /** @brief Mesh made by code. Everything is copied. */
    struct MeshData {
        static constexpr u32 MAX_LODS      = 8;
        static constexpr u32 MAX_SUBMESHES = 64; ///< Of all LODs together.
        static constexpr u32 MAX_SLOTS     = 32;

        VertexFormat            format = VertexFormat::Static;
        Aabb                    bounds;
        u32                     slot_count = 1;
        Span<const MeshLodData> lods; ///< From fine to coarse.
    };

} // namespace wmoge::render
