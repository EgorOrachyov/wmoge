// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "probe_atlas_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <tuple>

namespace wmoge::render::detail {

    Status ProbeAtlas::initialize(u32 max_probes, u32 max_volumes) noexcept {
        // Rooms are usually flat, so the sides differ. 262,144 probes give 128 x 64 x 32.
        m_size = {4, 2, 1};
        for (u32 axis = 0; u64{m_size.x} * m_size.y * m_size.z < max_probes; axis = (axis + 1) % 3) {
            m_size[axis] *= 2;
        }

        m_probe_count = 0;
        return m_boxes.try_reserve(max_volumes, WG_ALLOC_META("probe atlas"));
    }

    bool ProbeAtlas::is_free(const Box& box) const noexcept {
        if (box.end.x > m_size.x || box.end.y > m_size.y || box.end.z > m_size.z) {
            return false;
        }

        return std::ranges::none_of(m_boxes, [&](const Box& other) {
            return box.begin.x < other.end.x && other.begin.x < box.end.x && box.begin.y < other.end.y
                   && other.begin.y < box.end.y && box.begin.z < other.end.z && other.begin.z < box.end.z;
        });
    }

    Optional<ProbePlacement> ProbeAtlas::allocate(const Vec3u& counts) noexcept {
        constexpr u32 ORDERS[][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};

        Optional<ProbePlacement> best;
        const auto               test = [&](const Vec3u& offset) {
            for (const auto& axes : ORDERS) {
                ProbePlacement placement{.offset = offset};
                for (u32 i = 0; i < 3; ++i) {
                    placement.size[axes[i]] = counts[i];
                    placement.axes[i]       = axes[i];
                }

                // Boxes near the origin leave the largest free space.
                const auto get_end = [](const ProbePlacement& value) {
                    const Vec3u end = value.offset + value.size;
                    return std::tuple(end.z, end.y, end.x);
                };
                if ((!best || get_end(placement) < get_end(*best)) && is_free({offset, offset + placement.size})) {
                    best = placement;
                }
            }
        };
        if (!m_boxes.full()) {
            test({0, 0, 0});
            for (const Box& box : m_boxes) {
                test({box.end.x, box.begin.y, box.begin.z});
                test({box.begin.x, box.end.y, box.begin.z});
                test({box.begin.x, box.begin.y, box.end.z});
            }
        }

        if (best) {
            m_boxes.push_back({best->offset, best->offset + best->size});
            m_probe_count += counts.x * counts.y * counts.z;
        }

        return best;
    }

    Affine3 ProbeAtlas::get_atlas_from_unit(const ProbePlacement& placement, const Vec3u& counts) const noexcept {
        Affine3 result;
        for (u32 axis = 0; axis < 3; ++axis) {
            const u32  target = placement.axes[axis];
            const auto texels = static_cast<f32>(m_size[target]);
            const auto steps  = static_cast<f32>(counts[axis] - 1);
            Vec4       row; // Probes lie in the centers of texels.
            row[axis]      = steps / texels;
            row.w          = (static_cast<f32>(placement.offset[target]) + 0.5f + 0.5f * steps) / texels;
            result[target] = row;
        }

        return result;
    }

    void ProbeAtlas::free(const ProbePlacement& placement) noexcept {
        auto* const box = std::ranges::find(m_boxes, placement.offset, &Box::begin);
        WG_VERIFY(box != m_boxes.end(), "The volume has no place in the atlas");
        *box = m_boxes.back();
        m_boxes.pop_back();
        m_probe_count -= placement.size.x * placement.size.y * placement.size.z;
    }

} // namespace wmoge::render::detail
