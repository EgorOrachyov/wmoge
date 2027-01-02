// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "bvh_internal.hpp"

#include <wmoge/math/geometry.hpp>

#include <algorithm>
#include <limits>

namespace wmoge::light_baking::detail {

    namespace {

        constexpr u32 BIN_COUNT      = 16;
        constexpr u32 MAX_LEAF_SIZE  = 4;
        constexpr u32 BALANCED_DEPTH = 32; ///< Halving the rest from here on keeps the tree below its maximum depth.

        struct Item {
            Aabb bounds;
            Vec3 center;
            u32  triangle = 0;
        };

        struct Task {
            u32 node  = 0;
            u32 first = 0;
            u32 count = 0;
            u32 depth = 0;
        };

        struct Bin {
            Aabb bounds;
            u32  count = 0;
        };

        [[nodiscard]] f32 get_area(const Aabb& bounds) noexcept {
            if (bounds.is_empty()) {
                return 0.0f;
            }

            const Vec3 size = bounds.max - bounds.min;
            return size.x * size.y + size.y * size.z + size.z * size.x;
        }

        [[nodiscard]] u32 get_bin(const Vec3& center, const Aabb& centers, u32 axis) noexcept {
            const f32 place = (center[axis] - centers.min[axis]) / (centers.max[axis] - centers.min[axis]);
            return std::min(static_cast<u32>(place * static_cast<f32>(BIN_COUNT)), BIN_COUNT - 1);
        }

        /** @brief Sort the items into two groups that rays hit as rarely as possible. Return the size of the first. */
        [[nodiscard]] u32 split(Span<Item> items, u32 depth) {
            Aabb centers;
            for (const Item& item : items) {
                centers = math::merge(centers, item.center);
            }

            u32 best_axis = 0;
            u32 best_bin  = 0;
            f32 best_cost = std::numeric_limits<f32>::max();
            for (u32 axis = 0; axis < 3 && depth < BALANCED_DEPTH; ++axis) {
                if (centers.max[axis] <= centers.min[axis]) {
                    continue;
                }

                Bin bins[BIN_COUNT];
                for (const Item& item : items) {
                    Bin& bin   = bins[get_bin(item.center, centers, axis)];
                    bin.bounds = math::merge(bin.bounds, item.bounds);
                    ++bin.count;
                }

                f32  costs[BIN_COUNT]{};
                Aabb bounds;
                u32  count = 0;
                for (u32 i = 0; i + 1 < BIN_COUNT; ++i) {
                    bounds = math::merge(bounds, bins[i].bounds);
                    count += bins[i].count;
                    costs[i] = get_area(bounds) * static_cast<f32>(count);
                }

                bounds = {};
                count  = 0;
                for (u32 i = BIN_COUNT - 1; i > 0; --i) {
                    bounds = math::merge(bounds, bins[i].bounds);
                    count += bins[i].count;
                    const f32 cost = costs[i - 1] + get_area(bounds) * static_cast<f32>(count);
                    if (count > 0 && count < items.size() && cost < best_cost) {
                        best_cost = cost;
                        best_axis = axis;
                        best_bin  = i;
                    }
                }
            }

            if (best_bin > 0) {
                const auto second = std::partition(items.begin(), items.end(), [&](const Item& item) {
                    return get_bin(item.center, centers, best_axis) < best_bin;
                });
                return static_cast<u32>(second - items.begin());
            }

            // Halve groups of equal places and very deep ones.
            const Vec3 size   = centers.max - centers.min;
            const u32  axis   = size.x >= size.y && size.x >= size.z ? 0 : (size.y >= size.z ? 1 : 2);
            const auto middle = items.begin() + static_cast<std::ptrdiff_t>(items.size() / 2);
            std::nth_element(items.begin(), middle, items.end(), [axis](const Item& a, const Item& b) {
                return a.center[axis] < b.center[axis];
            });
            return static_cast<u32>(items.size() / 2);
        }

    } // namespace

    std::vector<BvhNode> build_bvh(std::vector<BvhTriangle>& triangles) {
        std::vector<BvhNode> nodes;
        if (triangles.empty()) {
            return nodes;
        }

        std::vector<Item> items(triangles.size());
        for (usize i = 0; i < triangles.size(); ++i) {
            const BvhTriangle& triangle = triangles[i];
            Aabb               bounds   = math::merge(Aabb(), triangle.corner);
            bounds                      = math::merge(bounds, triangle.corner + triangle.edge_a);
            bounds                      = math::merge(bounds, triangle.corner + triangle.edge_b);
            items[i] = {.bounds = bounds, .center = (bounds.min + bounds.max) * 0.5f, .triangle = static_cast<u32>(i)};
        }

        nodes.reserve(triangles.size());
        nodes.emplace_back();
        std::vector<Task> tasks{{.node = 0, .first = 0, .count = static_cast<u32>(items.size()), .depth = 1}};
        while (!tasks.empty()) {
            const Task task = tasks.back();
            tasks.pop_back();
            const Span<Item> range = Span<Item>(items).subspan(task.first, task.count);
            Aabb             bounds;
            for (const Item& item : range) {
                bounds = math::merge(bounds, item.bounds);
            }

            nodes[task.node].minimum = bounds.min;
            nodes[task.node].maximum = bounds.max;
            if (task.count <= MAX_LEAF_SIZE) {
                nodes[task.node].first = task.first;
                nodes[task.node].count = task.count;
                continue;
            }

            const u32 left         = split(range, task.depth);
            const u32 child        = static_cast<u32>(nodes.size());
            nodes[task.node].first = child;
            nodes.resize(nodes.size() + 2);
            tasks.push_back({.node = child, .first = task.first, .count = left, .depth = task.depth + 1});
            tasks.push_back({
                .node  = child + 1,
                .first = task.first + left,
                .count = task.count - left,
                .depth = task.depth + 1,
            });
        }

        std::vector<BvhTriangle> sorted(triangles.size());
        for (usize i = 0; i < items.size(); ++i) {
            sorted[i] = triangles[items[i].triangle];
        }

        triangles = std::move(sorted);
        return nodes;
    }

} // namespace wmoge::light_baking::detail
