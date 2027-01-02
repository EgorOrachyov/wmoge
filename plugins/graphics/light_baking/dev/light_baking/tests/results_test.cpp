// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "bvh_internal.hpp"
#include "cubemap_internal.hpp"
#include "probe_results_internal.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace wmoge::light_baking::test {

    namespace {

        using namespace detail;

        [[nodiscard]] ProbeResults make_results(u32 x, u32 y, u32 z) {
            ProbeResults results;
            results.counts = {x, y, z};
            results.valid.resize(usize{x} * y * z, 1);
            results.light.resize(results.valid.size() * LIGHT_GROUP_COUNT);
            return results;
        }

        TEST(ProbeResultsTest, FillsInvalidProbesFromTheirNeighbors) {
            // Three invalid probes between a bright and a dark end.
            ProbeResults results = make_results(5, 2, 2);
            for (usize probe = 0; probe < results.valid.size(); ++probe) {
                const usize x                   = probe % 5;
                results.valid[probe]            = x == 0 || x == 4;
                results.light[probe * 8 + 1][0] = x == 0 ? Vec3(8.0f) : Vec3(0.0f);

                // Light inside of a wall is wrong and must not spread.
                if (!results.valid[probe]) {
                    results.light[probe * 8 + 1][0] = Vec3(100.0f);
                }
            }

            ASSERT_TRUE(fill_invalid_probes(results));
            EXPECT_TRUE(std::ranges::all_of(results.valid, [](u8 valid) { return valid != 0; }));
            EXPECT_EQ(results.light[1 * 8 + 1][0], Vec3(8.0f));
            EXPECT_EQ(results.light[2 * 8 + 1][0], Vec3(4.0f));
            EXPECT_EQ(results.light[3 * 8 + 1][0], Vec3(0.0f));
            EXPECT_EQ(results.light[0 * 8 + 1][0], Vec3(8.0f));

            ProbeResults walls = make_results(2, 2, 2);
            std::ranges::fill(walls.valid, u8{0});
            EXPECT_FALSE(fill_invalid_probes(walls));
        }

        TEST(ProbeResultsTest, PacksOnlyGroupsWithLight) {
            ProbeResults results      = make_results(2, 2, 3);
            results.light[3 * 8 + 2]  = {Vec3(1.0f, 2.0f, 4.0f), Vec3(-1.0f), Vec3(0.5f), Vec3(0.0f)};
            results.light[11 * 8 + 7] = {Vec3(0.0f, 0.0f, 3.0f), Vec3(0.0f), Vec3(0.0f), Vec3(0.0f)};
            std::vector<u8>         groups;
            const std::vector<byte> part = pack_probes(results, groups);
            EXPECT_EQ(groups, (std::vector<u8>{2, 7}));
            ASSERT_EQ(part.size(), 2u * 3 * 12 * 4 * sizeof(u16));
            std::vector<u16> values(part.size() / sizeof(u16));
            std::memcpy(values.data(), part.data(), part.size());

            // Group, color channel, probe, then average and change along the axes.
            EXPECT_EQ(values[(0 * 12 + 3) * 4], 0x3C00);     // 1
            EXPECT_EQ(values[(1 * 12 + 3) * 4], 0x4000);     // 2
            EXPECT_EQ(values[(0 * 12 + 3) * 4 + 1], 0xBC00); // -1
            EXPECT_EQ(values[(0 * 12 + 3) * 4 + 2], 0x3800); // 0.5
            EXPECT_EQ(values[((3 + 2) * 12 + 11) * 4], to_half(3.0f));

            // Even a dark volume has contents.
            EXPECT_FALSE(pack_probes(make_results(2, 2, 2), groups).empty());
            EXPECT_EQ(groups, (std::vector<u8>{0}));
        }

        TEST(ProbeResultsTest, ConvertsToHalf) {
            EXPECT_EQ(to_half(0.0f), 0x0000);
            EXPECT_EQ(to_half(65504.0f), 0x7BFF);
            EXPECT_EQ(to_half(-1e9f), 0xFBFF);
            EXPECT_EQ(to_half(6.1035156e-5f), 0x0400); // Smallest normal number.
            EXPECT_EQ(to_half(5.9604645e-8f), 0x0001); // Smallest number.
            EXPECT_EQ(to_half(1.9999f), 0x4000);       // Rounding carries into the exponent.
        }

        /** @brief Return the distance of the first triangle on a ray like the shader, or infinity. */
        [[nodiscard]] f32 trace(
            const std::vector<BvhNode>&     nodes,
            const std::vector<BvhTriangle>& triangles,
            const Vec3&                     origin,
            const Vec3&                     direction,
            u32&                            out_depth
        ) {
            f32                              nearest = INFINITY;
            std::vector<std::pair<u32, u32>> waiting{{0u, 1u}};
            while (!waiting.empty()) {
                const auto [index, depth] = waiting.back();
                waiting.pop_back();
                out_depth            = std::max(out_depth, depth);
                const BvhNode& node  = nodes.at(index);
                f32            first = 0.0f;
                f32            last  = nearest;
                for (usize axis = 0; axis < 3; ++axis) {
                    const f32 a = (node.minimum[axis] - origin[axis]) / direction[axis];
                    const f32 b = (node.maximum[axis] - origin[axis]) / direction[axis];
                    first       = std::max(first, std::min(a, b));
                    last        = std::min(last, std::max(a, b));
                }

                if (first > last) {
                    continue;
                }

                if (node.count == 0) {
                    waiting.emplace_back(node.first, depth + 1);
                    waiting.emplace_back(node.first + 1, depth + 1);
                }

                for (u32 i = node.first; i < node.first + node.count; ++i) {
                    const BvhTriangle& triangle    = triangles.at(i);
                    const Vec3         across      = math::cross(direction, triangle.edge_b);
                    const f32          determinant = math::dot(triangle.edge_a, across);
                    const Vec3         offset      = origin - triangle.corner;
                    const Vec3         second      = math::cross(offset, triangle.edge_a);
                    const f32          u           = math::dot(offset, across) / determinant;
                    const f32          v           = math::dot(direction, second) / determinant;
                    const f32          distance    = math::dot(triangle.edge_b, second) / determinant;
                    if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && distance > 0.0f) {
                        nearest = std::min(nearest, distance);
                    }
                }
            }

            return nearest;
        }

        TEST(BvhTest, FindsTheSameTrianglesAsASearchThroughAll) {
            u32        state  = 7;
            const auto random = [&] {
                state = state * 1664525 + 1013904223;
                return static_cast<f32>(state >> 8) / 16777216.0f;
            };
            std::vector<BvhTriangle> triangles(3000);
            for (usize i = 0; i < triangles.size(); ++i) {
                // Many triangles at one point cannot be split by their place.
                triangles[i].corner = i < 200 ? Vec3(5.0f) : Vec3(random(), random(), random()) * 20.0f;
                triangles[i].edge_a = Vec3(random(), random(), random()) * 3.0f - Vec3(1.5f);
                triangles[i].edge_b = Vec3(random(), random(), random()) * 3.0f - Vec3(1.5f);
                triangles[i].tile   = static_cast<u32>(i);
            }

            const std::vector<BvhTriangle> all(triangles);
            const std::vector<BvhNode>     nodes = build_bvh(triangles);
            std::vector<u32>               tiles;
            for (const BvhTriangle& triangle : triangles) {
                tiles.push_back(triangle.tile);
            }

            std::ranges::sort(tiles);
            for (usize i = 0; i < tiles.size(); ++i) {
                ASSERT_EQ(tiles[i], i);
            }

            BvhNode everything;
            everything.minimum = Vec3(-1e6f);
            everything.maximum = Vec3(1e6f);
            everything.count   = static_cast<u32>(all.size());
            u32 depth          = 0;
            u32 hits           = 0;
            for (u32 i = 0; i < 500; ++i) {
                const Vec3 origin    = Vec3(random(), random(), random()) * 20.0f;
                const Vec3 direction = math::normalize(Vec3(random(), random(), random()) - Vec3(0.5f));
                u32        unused    = 0;
                const f32  expected  = trace({everything}, all, origin, direction, unused);
                ASSERT_EQ(trace(nodes, triangles, origin, direction, depth), expected);
                hits += std::isfinite(expected) ? 1 : 0;
            }

            EXPECT_GT(hits, 100u);
            EXPECT_LE(depth, MAX_BVH_DEPTH);
            std::vector<BvhTriangle> none;
            EXPECT_TRUE(build_bvh(none).empty());
        }

        TEST(CubemapTest, FiltersByRoughness) {
            Cubemap cubemap{.size = 64};
            cubemap.pixels.resize(usize{6} * 64 * 64, Vec3(1.0f, 2.0f, 0.0f));
            for (u32 i = 0; i < 64 * 64; ++i) {
                cubemap.pixels[i] = Vec3(7.0f, 2.0f, 0.0f); // A bright wall along +X.
            }

            make_relative(cubemap);
            EXPECT_NEAR(cubemap.at(1, 5, 5).x, 0.5f, 1e-3f); // The average of red was two.
            EXPECT_NEAR(cubemap.at(0, 5, 5).x, 3.5f, 1e-3f);
            EXPECT_NEAR(cubemap.at(3, 5, 5).y, 1.0f, 1e-3f);
            EXPECT_EQ(cubemap.at(3, 5, 5).z, 0.0f);

            const std::vector<Cubemap> mips = filter_by_roughness(cubemap);
            ASSERT_EQ(mips.size(), 5u);
            EXPECT_EQ(mips.back().size, 4u);
            for (const Cubemap& mip : mips) {
                for (const Vec3& pixel : mip.pixels) {
                    ASSERT_NEAR(pixel.y, 1.0f, 1e-3f); // Equal light stays equal.
                }
            }

            // Rough surfaces opposite of the wall stay dark, those beside it become brighter.
            EXPECT_GT(mips.back().at(0, 2, 2).x, 2.0f);
            EXPECT_LT(mips.back().at(1, 2, 2).x, 1.0f);
            EXPECT_GT(mips.back().at(4, 3, 2).x, mips.back().at(4, 0, 2).x);
            EXPECT_NEAR(mips[1].at(4, 16, 16).x, 0.5f, 0.05f);
        }

    } // namespace

} // namespace wmoge::light_baking::test
