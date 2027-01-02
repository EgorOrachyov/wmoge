// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/vec.hpp>

#include <string>
#include <vector>

namespace wmoge::mesh_tools::detail {

    /** @brief Triangles with one material. Arrays of missing data are empty. V points up, as in most tools. */
    struct SourceSurface {
        std::string       material{};
        std::vector<Vec3> positions{};
        std::vector<Vec3> normals{};
        std::vector<Vec3> tangents{};
        std::vector<Vec3> bitangents{};
        std::vector<Vec2> uvs{};
        std::vector<Vec2> uvs2{};
        std::vector<Vec4> colors{};
        std::vector<u32>  indices{};
        bool              has_skin = false;
    };

    /** @brief Version of an object for one distance. */
    struct SourceLod {
        u32              level = 0;
        Affine3          scene_from_object; ///< Y is up and the unit is a meter.
        std::vector<u32> surfaces{};
    };

    struct SourceObject {
        std::string            name{};
        std::vector<SourceLod> lods{}; ///< From fine to coarse.
    };

    /** @brief Contents of a file without any types of the library that read it. */
    struct SourceScene {
        std::vector<SourceSurface> surfaces{};
        std::vector<SourceObject>  objects{};
    };

    /** @brief Calculate the tangents of a surface with normals and UVs. Splits vertices where they differ. */
    void calculate_tangents(SourceSurface& surface);

    [[nodiscard]] bool
    read_scene(Span<const byte> file, StringView extension, SourceScene& out_scene, std::string& out_error);

} // namespace wmoge::mesh_tools::detail
