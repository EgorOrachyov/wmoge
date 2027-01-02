// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../src/scene/probe_atlas_internal.hpp"

#include <wmoge/core/memory/system_allocator.hpp>

#include <gtest/gtest.h>

#include <iterator>
#include <vector>

namespace wmoge::render::detail {

    namespace {

        class ProbeAtlasTest : public testing::Test {
        protected:
            [[nodiscard]] static bool overlaps(const ProbePlacement& a, const ProbePlacement& b) {
                for (usize axis = 0; axis < 3; ++axis) {
                    if (a.offset[axis] >= b.offset[axis] + b.size[axis]
                        || b.offset[axis] >= a.offset[axis] + a.size[axis]) {
                        return false;
                    }
                }

                return true;
            }

            SystemAllocator m_allocator;
            ProbeAtlas      m_atlas{m_allocator};
        };

        TEST_F(ProbeAtlasTest, HasRoomForAllProbes) {
            ASSERT_TRUE(m_atlas.initialize(262'144, 4));
            EXPECT_EQ(m_atlas.get_size(), Vec3u(128, 64, 32));
            ASSERT_TRUE(m_atlas.initialize(1000, 4));
            const Vec3u& size = m_atlas.get_size();
            EXPECT_GE(size.x * size.y * size.z, 1000u);
        }

        TEST_F(ProbeAtlasTest, PlacesGridsApart) {
            ASSERT_TRUE(m_atlas.initialize(4096, 64));
            const Vec3u                 sizes[] = {{9, 4, 7}, {3, 3, 3}, {2, 8, 5}, {12, 3, 2}, {1, 1, 1}};
            std::vector<ProbePlacement> placements;
            for (u32 i = 0; i < 15; ++i) {
                const Vec3u& counts    = sizes[i % std::size(sizes)];
                const auto   placement = m_atlas.allocate(counts);
                ASSERT_TRUE(placement) << i;
                for (u32 axis = 0; axis < 3; ++axis) {
                    EXPECT_EQ(placement->size[placement->axes[axis]], counts[axis]);
                    EXPECT_LE(placement->offset[axis] + placement->size[axis], m_atlas.get_size()[axis]);
                }

                for (const ProbePlacement& other : placements) {
                    EXPECT_FALSE(overlaps(*placement, other)) << i;
                }

                placements.push_back(*placement);
            }

            EXPECT_EQ(m_atlas.get_probe_count(), 3u * (252 + 27 + 80 + 72 + 1));
            for (const ProbePlacement& placement : placements) {
                m_atlas.free(placement);
            }

            EXPECT_EQ(m_atlas.get_probe_count(), 0u);
        }

        TEST_F(ProbeAtlasTest, TurnsGridsAndReusesSpace) {
            ASSERT_TRUE(m_atlas.initialize(8, 4));
            ASSERT_EQ(m_atlas.get_size(), Vec3u(4, 2, 1));
            const auto placement = m_atlas.allocate({1, 2, 4});
            ASSERT_TRUE(placement);
            EXPECT_EQ(placement->size, Vec3u(4, 2, 1));
            EXPECT_FALSE(m_atlas.allocate({1, 1, 1}));
            m_atlas.free(*placement);
            EXPECT_TRUE(m_atlas.allocate({2, 2, 1}));
            EXPECT_TRUE(m_atlas.allocate({2, 1, 2}));
            EXPECT_FALSE(m_atlas.allocate({1, 1, 1}));
        }

        TEST_F(ProbeAtlasTest, LimitsTheNumberOfGrids) {
            ASSERT_TRUE(m_atlas.initialize(4096, 2));
            EXPECT_TRUE(m_atlas.allocate({1, 1, 1}));
            EXPECT_TRUE(m_atlas.allocate({1, 1, 1}));
            EXPECT_FALSE(m_atlas.allocate({1, 1, 1}));
        }

        TEST_F(ProbeAtlasTest, OuterProbesLieOnTheBox) {
            ASSERT_TRUE(m_atlas.initialize(4096, 4));
            ASSERT_TRUE(m_atlas.allocate({3, 3, 3}));
            const Vec3u counts    = {5, 2, 7};
            const auto  placement = m_atlas.allocate(counts);
            ASSERT_TRUE(placement);
            const Vec3u&  size      = m_atlas.get_size();
            const Affine3 transform = m_atlas.get_atlas_from_unit(*placement, counts);
            for (u32 corner = 0; corner < 8; ++corner) {
                const Vec3u side = {corner & 1, corner >> 1 & 1, corner >> 2};
                const auto  get  = [&](u32 axis) { return static_cast<f32>(side[axis]) - 0.5f; };
                const Vec3  uvw  = math::transform_point(transform, {get(0), get(1), get(2)});
                for (u32 axis = 0; axis < 3; ++axis) {
                    const u32 target = placement->axes[axis];
                    const u32 texel  = placement->offset[target] + side[axis] * (counts[axis] - 1);
                    EXPECT_NEAR(uvw[target] * static_cast<f32>(size[target]), static_cast<f32>(texel) + 0.5f, 1e-3f);
                }
            }
        }

    } // namespace

} // namespace wmoge::render::detail
