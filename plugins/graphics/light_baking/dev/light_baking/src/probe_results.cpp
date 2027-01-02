// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "probe_results_internal.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace wmoge::light_baking::detail {

    namespace {

        /** @brief Nits that nobody sees. A few paths always slip through the seams between two meshes. */
        constexpr f32 DARK_LUMINANCE = 1e-3f;

    } // namespace

    bool fill_invalid_probes(ProbeResults& results) {
        const auto&      counts = results.counts;
        const usize      total  = results.valid.size();
        const usize      steps[]{1, counts[0], usize{counts[0]} * counts[1]};
        std::vector<u32> waiting;
        for (usize i = 0; i < total; ++i) {
            if (!results.valid[i]) {
                waiting.push_back(static_cast<u32>(i));
                std::fill_n(
                    results.light.begin() + static_cast<std::ptrdiff_t>(i * LIGHT_GROUP_COUNT),
                    LIGHT_GROUP_COUNT,
                    ProbeLight{}
                );
            }
        }

        if (waiting.size() == total) {
            return false;
        }

        while (!waiting.empty()) {
            // Probes filled in this round must not influence each other, or the result would depend on the order.
            std::vector<u32> filled;
            std::vector<u32> remaining;
            for (const u32 probe : waiting) {
                const u32 place[]{
                    probe % counts[0],
                    probe / counts[0] % counts[1],
                    probe / (counts[0] * counts[1]),
                };
                ProbeLight* const target = &results.light[usize{probe} * LIGHT_GROUP_COUNT];
                u32               count  = 0;
                const auto        add    = [&](usize neighbor) {
                    if (!results.valid[neighbor]) {
                        return;
                    }

                    ++count;
                    for (usize group = 0; group < LIGHT_GROUP_COUNT; ++group) {
                        for (usize i = 0; i < 4; ++i) {
                            target[group][i] += results.light[neighbor * LIGHT_GROUP_COUNT + group][i];
                        }
                    }
                };
                for (u32 axis = 0; axis < 3; ++axis) {
                    if (place[axis] > 0) {
                        add(probe - steps[axis]);
                    }

                    if (place[axis] + 1 < counts[axis]) {
                        add(probe + steps[axis]);
                    }
                }

                for (usize group = 0; group < LIGHT_GROUP_COUNT && count > 0; ++group) {
                    for (Vec3& value : target[group]) {
                        value = value * (1.0f / static_cast<f32>(count));
                    }
                }

                (count > 0 ? filled : remaining).push_back(probe);
            }

            for (const u32 probe : filled) {
                results.valid[probe] = 1;
            }

            waiting = std::move(remaining);
        }

        return true;
    }

    std::vector<byte> pack_probes(const ProbeResults& results, std::vector<u8>& out_groups) {
        const usize      probe_count = results.valid.size();
        std::vector<u16> values;
        out_groups.clear();
        for (usize group = 0; group < LIGHT_GROUP_COUNT; ++group) {
            bool is_dark = true;
            for (usize probe = 0; probe < probe_count && is_dark; ++probe) {
                const Vec3& average = results.light[probe * LIGHT_GROUP_COUNT + group][0];
                is_dark             = std::max({average.x, average.y, average.z}) < DARK_LUMINANCE;
            }

            if (is_dark) {
                continue;
            }

            out_groups.push_back(static_cast<u8>(group));
            for (usize channel = 0; channel < 3; ++channel) {
                for (usize probe = 0; probe < probe_count; ++probe) {
                    for (const Vec3& value : results.light[probe * LIGHT_GROUP_COUNT + group]) {
                        values.push_back(to_half(value[channel]));
                    }
                }
            }
        }

        if (values.empty()) {
            // A cooked part cannot be empty, so a dark volume contains one dark group.
            out_groups.push_back(0);
            values.resize(probe_count * 12);
        }

        std::vector<byte> part(values.size() * sizeof(u16));
        std::memcpy(part.data(), values.data(), part.size());
        return part;
    }

    u16 to_half(f32 value) noexcept {
        constexpr f32 MAX_HALF = 65504.0f;
        const u32     sign     = value < 0.0f ? 0x8000u : 0u;
        const f32     size     = std::min(std::abs(value), MAX_HALF);
        if (size < 6.1035156e-5f) {
            return static_cast<u16>(sign | static_cast<u32>(std::lround(size * 16777216.0f)));
        }

        // Rounding can carry into the exponent, which gives the next larger number.
        const u32 bits = std::bit_cast<u32>(size);
        return static_cast<u16>(sign | std::min(((bits - 0x3800'0000u) + 0x1000u) >> 13, 0x7BFFu));
    }

} // namespace wmoge::light_baking::detail
