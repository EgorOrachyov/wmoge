// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/math/vec.hpp>

#include <array>
#include <vector>

namespace wmoge::light_baking::detail {

    inline constexpr u32 LIGHT_GROUP_COUNT = 8;

    /** @brief Light at one point: the average, then twice the average multiplied by the direction. */
    using ProbeLight = std::array<Vec3, 4>;

    struct ProbeResults {
        std::array<u32, 3>      counts{}; ///< Along the axes.
        std::vector<ProbeLight> light{};  ///< All groups of the first probe, then the next one.
        std::vector<u8>         valid{};  ///< Zero for probes inside of walls.
    };

    /**
     * @brief Give invalid probes the average of their neighbors, starting at the valid ones.
     * Without any valid probe, all become dark and the function returns false.
     */
    bool fill_invalid_probes(ProbeResults& results);

    /** @brief Return the base part of a `LightProbes` asset and the groups that have light. */
    [[nodiscard]] std::vector<byte> pack_probes(const ProbeResults& results, std::vector<u8>& out_groups);

    /** @brief Convert to 16 bits, rounded to the nearest value and limited to the largest one. */
    [[nodiscard]] u16 to_half(f32 value) noexcept;

} // namespace wmoge::light_baking::detail
