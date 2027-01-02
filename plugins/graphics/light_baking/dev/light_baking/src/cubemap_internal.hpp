// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>

#include <vector>

namespace wmoge::light_baking::detail {

    /** @brief Cubemap with six square faces in the order +X, -X, +Y, -Y, +Z, -Z. */
    struct Cubemap {
        u32               size = 0;
        std::vector<Vec3> pixels{};

        [[nodiscard]] Vec3& at(u32 face, u32 x, u32 y) { return pixels[(usize{face} * size + y) * size + x]; }
        [[nodiscard]] const Vec3& at(u32 face, u32 x, u32 y) const {
            return pixels[(usize{face} * size + y) * size + x];
        }
    };

    /** @brief Return the direction of a point on a face. Both coordinates lie between -1 and 1. */
    [[nodiscard]] Vec3 get_cube_direction(u32 face, f32 x, f32 y) noexcept;

    /** @brief Divide each color by its average over all directions, so that only differences remain. */
    void make_relative(Cubemap& cubemap);

    /** @brief Return mips for rising roughness, from zero in the first to one in the last, which has 4 x 4 pixels. */
    [[nodiscard]] std::vector<Cubemap> filter_by_roughness(const Cubemap& cubemap);

} // namespace wmoge::light_baking::detail
