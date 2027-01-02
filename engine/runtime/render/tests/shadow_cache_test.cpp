// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../src/passes/shadow_views_internal.hpp"
#include "../src/scene/scene_lights_internal.hpp"
#include "../src/scene/shadow_cache_internal.hpp"

#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/math/intersection.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

namespace wmoge::render::detail {
    namespace {

        [[nodiscard]] bool overlap(const AtlasTile& a, const AtlasTile& b) {
            return a.x < b.x + b.size && b.x < a.x + a.size && a.y < b.y + b.size && b.y < a.y + a.size;
        }

        TEST(TileAllocator, FillsTheWholeTextureWithoutOverlap) {
            SystemAllocator memory;
            TileAllocator   allocator(memory);
            ASSERT_TRUE(allocator.initialize(1024, 128));

            std::vector<AtlasTile> tiles;
            u32                    area = 0;
            for (const u32 size : {512u, 128u, 256u, 128u, 512u, 256u, 512u}) {
                tiles.push_back(allocator.allocate(size));
                ASSERT_EQ(tiles.back().size, size);
                area += size * size;
            }

            for (AtlasTile tile = allocator.allocate(128); tile.size != 0; tile = allocator.allocate(128)) {
                tiles.push_back(tile);
                area += tile.size * tile.size;
            }

            EXPECT_EQ(area, 1024u * 1024u);
            for (usize i = 0; i < tiles.size(); ++i) {
                EXPECT_LE(tiles[i].x + tiles[i].size, 1024u);
                EXPECT_LE(tiles[i].y + tiles[i].size, 1024u);
                for (usize k = 0; k < i; ++k) {
                    EXPECT_FALSE(overlap(tiles[i], tiles[k]));
                }
            }
        }

        TEST(TileAllocator, JoinsFreeNeighbors) {
            SystemAllocator memory;
            TileAllocator   allocator(memory);
            ASSERT_TRUE(allocator.initialize(1024, 128));

            std::vector<AtlasTile> tiles;
            for (AtlasTile tile = allocator.allocate(128); tile.size != 0; tile = allocator.allocate(128)) {
                tiles.push_back(tile);
            }

            ASSERT_EQ(tiles.size(), 64u);
            std::ranges::shuffle(tiles, std::mt19937(3));
            for (const AtlasTile& tile : tiles) {
                allocator.free(tile);
            }

            EXPECT_EQ(allocator.allocate(1024).size, 1024u);
        }

        class ShadowCacheTest : public ::testing::Test {
        protected:
            void SetUp() override { ASSERT_TRUE(m_cache.initialize(4096, 64, 64)); }

            [[nodiscard]] std::vector<ShadowUpdate>
            update(const std::vector<ShadowRequest>& requests, u32 budget = 64) {
                m_cache.update(requests, budget);
                const auto updates = m_cache.get_updates();
                return {updates.begin(), updates.end()};
            }

            SystemAllocator m_memory;
            ShadowCache     m_cache{m_memory};
        };

        TEST_F(ShadowCacheTest, DrawsOnlyWhatHasChanged) {
            const std::vector<ShadowRequest> requests = {
                {.light = 1, .size = 500.0f, .importance = 2.0f},
                {.light = 2, .tile_count = 6, .size = 300.0f, .importance = 1.0f},
            };
            auto updates = update(requests);
            ASSERT_EQ(updates.size(), 2u);
            EXPECT_EQ(updates[0].work, ShadowWork::Both);
            EXPECT_EQ(m_cache.get_tiles(1).size(), 1u);
            EXPECT_EQ(m_cache.get_tiles(1)[0].size, 512u);
            EXPECT_EQ(m_cache.get_tiles(2).size(), 6u);
            EXPECT_TRUE(update(requests).empty());

            m_cache.change_object(2, false);
            updates = update(requests);
            ASSERT_EQ(updates.size(), 1u);
            EXPECT_EQ(updates[0].light, 2u);
            EXPECT_EQ(updates[0].work, ShadowWork::Moving);

            m_cache.change_object(1, true);
            updates = update(requests);
            ASSERT_EQ(updates.size(), 1u);
            EXPECT_EQ(updates[0].work, ShadowWork::Both);

            // The static tile does not fit a light that has moved.
            m_cache.change_light(1);
            updates = update(requests);
            ASSERT_EQ(updates.size(), 1u);
            EXPECT_EQ(updates[0].work, ShadowWork::Everything);
            EXPECT_TRUE(update(requests).empty());
            m_cache.change_object(1, false);
            updates = update(requests);
            ASSERT_EQ(updates.size(), 1u);
            EXPECT_EQ(updates[0].work, ShadowWork::Both);
        }

        TEST_F(ShadowCacheTest, MovingLightsThenNewOnesThenTheLargest) {
            const std::vector<ShadowRequest> old = {
                {.light = 1, .size = 200.0f, .importance = 3.0f},
                {.light = 2, .size = 200.0f, .importance = 2.0f},
                {.light = 3, .size = 200.0f, .importance = 1.0f},
            };
            static_cast<void>(update(old));
            m_cache.change_object(1, false);
            m_cache.change_object(2, false);
            m_cache.change_light(3);

            std::vector<ShadowRequest> requests = old;
            requests.push_back({.light = 4, .size = 200.0f, .importance = 0.5f});
            const auto updates = update(requests, 3);
            ASSERT_EQ(updates.size(), 3u);
            EXPECT_EQ(updates[0].light, 3u);
            EXPECT_EQ(updates[1].light, 4u);
            EXPECT_EQ(updates[2].light, 1u);

            const auto rest = update(requests, 3);
            ASSERT_EQ(rest.size(), 1u);
            EXPECT_EQ(rest[0].light, 2u);
        }

        TEST_F(ShadowCacheTest, TheBudgetDelaysButNeverForgets) {
            std::vector<ShadowRequest> requests;
            for (u32 i = 0; i < 8; ++i) {
                requests.push_back(
                    {.light      = i,
                     .tile_count = i % 2 == 0 ? 6u : 1u,
                     .size       = 128.0f,
                     .importance = 8.0f - static_cast<f32>(i)}
                );
            }

            u32 frames = 0;
            u32 drawn  = 0;
            while (drawn < requests.size()) {
                const auto updates = update(requests, 6);
                u32        tiles   = 0;
                for (const ShadowUpdate& entry : updates) {
                    tiles += static_cast<u32>(m_cache.get_tiles(entry.light).size());
                }

                ASSERT_GT(tiles, 0u);
                ASSERT_LE(tiles, 6u);
                drawn += static_cast<u32>(updates.size());
                ASSERT_LT(++frames, 10u);
            }

            // Constant changes of all lights still reach each one.
            std::vector<u32> counts(requests.size());
            for (u32 frame = 0; frame < 60; ++frame) {
                for (const ShadowRequest& request : requests) {
                    m_cache.change_object(request.light, false);
                }

                for (const ShadowUpdate& entry : update(requests, 6)) {
                    ++counts[entry.light];
                }
            }

            EXPECT_GE(*std::ranges::min_element(counts), 3u);
        }

        TEST_F(ShadowCacheTest, WaitingLightsHaveNoContents) {
            const std::vector<ShadowRequest> requests = {
                {.light = 1, .tile_count = 6, .size = 128.0f, .importance = 2.0f},
                {.light = 2, .size = 128.0f, .importance = 1.0f},
            };
            static_cast<void>(update(requests, 6));
            EXPECT_EQ(m_cache.get_state(1), ShadowState::Ready);
            EXPECT_EQ(m_cache.get_state(2), ShadowState::Waiting);
            EXPECT_EQ(m_cache.get_state(3), ShadowState::None);
            static_cast<void>(update(requests, 6));
            EXPECT_EQ(m_cache.get_state(2), ShadowState::Ready);
        }

        TEST_F(ShadowCacheTest, LightsShareTheAtlas) {
            std::vector<ShadowRequest> requests;
            const auto                 add = [&] {
                const auto i = static_cast<u32>(requests.size());
                requests.push_back({.light = i, .size = 3000.0f, .importance = 50.0f - static_cast<f32>(i)});
            };
            for (u32 i = 0; i < 4; ++i) {
                add();
            }

            static_cast<void>(update(requests));
            EXPECT_EQ(m_cache.get_tiles(0)[0].size, 2048u);

            // The next light makes all tiles smaller. It waits until there is space, and nobody loses a shadow.
            add();
            for (u32 frame = 0; frame < 6; ++frame) {
                EXPECT_LE(update(requests, 1).size(), 1u);
                for (u32 i = 0; i < 4; ++i) {
                    EXPECT_EQ(m_cache.get_state(i), ShadowState::Ready);
                }

                EXPECT_NE(m_cache.get_state(4), ShadowState::NoSpace);
            }

            EXPECT_EQ(m_cache.get_state(4), ShadowState::Ready);
            for (u32 i = 0; i < 5; ++i) {
                EXPECT_EQ(m_cache.get_tiles(i)[0].size, 1024u) << i;
            }

            EXPECT_TRUE(update(requests).empty());

            // One light less is not enough to change the sizes again, because the next one could follow soon.
            requests.pop_back();
            EXPECT_TRUE(update(requests).empty());
            requests.pop_back();
            requests.pop_back();
            static_cast<void>(update(requests));
            EXPECT_EQ(m_cache.get_tiles(0)[0].size, 2048u);
        }

        TEST(ShadowCacheSpace, AFullAtlasDropsTheLeastImportant) {
            // 16 of the smallest tiles fill the atlas.
            SystemAllocator memory;
            ShadowCache     cache(memory);
            ASSERT_TRUE(cache.initialize(512, 32, 32));
            std::vector<ShadowRequest> requests;
            for (u32 i = 0; i < 20; ++i) {
                requests.push_back({.light = i, .size = 300.0f, .importance = 50.0f - static_cast<f32>(i)});
            }

            for (u32 frame = 0; frame < 3; ++frame) {
                cache.update(requests, 64);
                for (u32 i = 0; i < 20; ++i) {
                    EXPECT_EQ(cache.get_state(i), i < 16 ? ShadowState::Ready : ShadowState::NoSpace) << i;
                }
            }

            EXPECT_TRUE(cache.get_updates().empty()) << "A full atlas must not cause work in every frame";

            // A light that becomes much more important takes the place of the last one.
            requests.pop_back();
            requests.insert(requests.begin(), {.light = 19, .size = 300.0f, .importance = 90.0f});
            cache.update(requests, 64);
            EXPECT_EQ(cache.get_state(19), ShadowState::Ready);
            EXPECT_EQ(cache.get_state(14), ShadowState::Ready);
            EXPECT_EQ(cache.get_state(15), ShadowState::NoSpace);
        }

        TEST_F(ShadowCacheTest, LightsOutsideTheViewKeepTheirTilesUntilSpaceIsNeeded) {
            static_cast<void>(update({{.light = 1, .size = 2048.0f, .importance = 5.0f}}));
            EXPECT_TRUE(update({}).empty());
            EXPECT_EQ(m_cache.get_state(1), ShadowState::Ready);
            EXPECT_TRUE(update({{.light = 1, .size = 2048.0f, .importance = 5.0f}}).empty());
            static_cast<void>(update({}));

            std::vector<ShadowRequest> others;
            for (u32 i = 2; i < 6; ++i) {
                others.push_back({.light = i, .size = 2048.0f, .importance = 1.0f});
            }

            EXPECT_EQ(update(others).size(), 4u);
            EXPECT_EQ(m_cache.get_state(1), ShadowState::None);
        }

        TEST_F(ShadowCacheTest, SmallChangesOfTheSizeKeepTheTile) {
            const auto draw = [&](f32 size) { return update({{.light = 1, .size = size, .importance = 1.0f}}).size(); };
            EXPECT_EQ(draw(500.0f), 1u);
            EXPECT_EQ(draw(600.0f), 0u);
            EXPECT_EQ(draw(230.0f), 0u);
            EXPECT_EQ(draw(700.0f), 1u);
            EXPECT_EQ(m_cache.get_tiles(1)[0].size, 1024u);
            EXPECT_EQ(draw(600.0f), 0u);
            EXPECT_EQ(draw(300.0f), 1u);
            EXPECT_EQ(m_cache.get_tiles(1)[0].size, 512u);
        }

        TEST(LightRange, ConesReachOnlyWhatIsInFront) {
            const LightDesc light{
                .type        = LightType::Spot,
                .direction   = {0.0f, 0.0f, -1.0f},
                .range       = 10.0f,
                .outer_angle = 0.5f,
            };
            EXPECT_TRUE(is_in_range(light, {.center = {0.0f, 0.0f, -5.0f}, .radius = 0.1f}));
            EXPECT_TRUE(is_in_range(light, {.center = {0.0f, 0.0f, -10.5f}, .radius = 1.0f}));
            EXPECT_TRUE(is_in_range(light, {.center = {3.2f, 0.0f, -5.0f}, .radius = 0.5f}));
            EXPECT_TRUE(is_in_range(light, {.center = {0.0f, 0.0f, 0.5f}, .radius = 1.0f}));
            EXPECT_FALSE(is_in_range(light, {.center = {0.0f, 0.0f, -11.5f}, .radius = 1.0f}));
            EXPECT_FALSE(is_in_range(light, {.center = {4.0f, 0.0f, -5.0f}, .radius = 0.5f}));
            EXPECT_FALSE(is_in_range(light, {.center = {0.0f, 0.0f, 3.0f}, .radius = 1.0f}));
        }

        TEST(LightRange, BoundsContainTheCone) {
            std::mt19937                        random(5);
            std::uniform_real_distribution<f32> unit(0.0f, 1.0f);
            for (const f32 angle : {0.1f, 0.6f, 0.79f, 1.0f, 1.5f}) {
                const LightDesc light{.type = LightType::Spot, .range = 10.0f, .outer_angle = angle};
                const Sphere    bounds = get_light_bounds(light);
                for (u32 i = 0; i < 1000; ++i) {
                    const f32  away     = angle * unit(random);
                    const f32  around   = 6.283f * unit(random);
                    const f32  distance = 10.0f * unit(random);
                    const Vec3 point =
                        Vec3(std::sin(away) * std::cos(around), std::sin(away) * std::sin(around), -std::cos(away))
                        * distance;
                    EXPECT_LE(math::length(point - bounds.center), bounds.radius * 1.001f) << angle;
                }
            }
        }

        TEST(ShadowViews, SidesOfAPointLightCoverAllDirections) {
            const LightDesc                     light{.position = {1.0f, 2.0f, 3.0f}, .range = 10.0f};
            std::mt19937                        random(5);
            std::uniform_real_distribution<f32> unit(-1.0f, 1.0f);
            for (u32 i = 0; i < 1000; ++i) {
                const Vec3 offset  = math::normalize(Vec3(unit(random), unit(random), unit(random))) * 5.0f;
                const f32  size[3] = {std::abs(offset.x), std::abs(offset.y), std::abs(offset.z)};
                const auto axis    = static_cast<u32>(std::max_element(size, size + 3) - size);
                const u32  side    = axis * 2 + (offset[axis] < 0.0f ? 1 : 0);

                const ShadowView view = make_light_view(light, side, 256);
                const Vec4       clip = view.clip_from_world * Vec4(light.position + offset, 1.0f);
                EXPECT_GT(clip.w, 0.0f);
                EXPECT_LE(std::max(std::abs(clip.x), std::abs(clip.y)), clip.w * (1.0f - 4.0f / 256.0f));
                EXPECT_TRUE(math::overlaps(view.frustum, Sphere{light.position + offset, 0.01f}));
                EXPECT_FALSE(math::overlaps(view.frustum, Sphere{light.position + offset * 4.0f, 0.01f}));
            }
        }

        TEST(ShadowViews, CascadesMoveByWholeTexels) {
            const CascadeCamera camera{.position = {0.3f, 1.7f, 0.0f}, .forward = {0.0f, 0.0f, -1.0f}, .tangent = 0.8f};
            const Vec3          sun    = math::normalize(Vec3(-0.4f, -1.0f, 0.3f));
            const Vec4          place  = {1.0f, 0.0f, -5.0f, 1.0f};
            const ShadowView    first  = make_cascade_view(get_cascade_bounds(camera, 0.1f, 10.0f), sun, 2048);
            const Vec4          before = first.clip_from_world * place;
            EXPECT_LT(std::max(std::abs(before.x), std::abs(before.y)), 1.0f);
            for (u32 i = 1; i < 20; ++i) {
                CascadeCamera moved = camera;
                moved.position.x += 0.013f * static_cast<f32>(i);
                moved.forward = math::normalize(Vec3(0.02f * static_cast<f32>(i), 0.0f, -1.0f));

                const ShadowView view  = make_cascade_view(get_cascade_bounds(moved, 0.1f, 10.0f), sun, 2048);
                const Vec4       after = view.clip_from_world * place;
                EXPECT_FLOAT_EQ(view.texel_size, first.texel_size);
                for (const f32 difference : {after.x - before.x, after.y - before.y}) {
                    const f32 texels = difference * 1024.0f;
                    EXPECT_NEAR(texels, std::round(texels), 0.02f);
                }
            }
        }

        TEST(ShadowViews, CascadeBoundsContainTheirPartOfTheView) {
            const CascadeCamera camera{.position = {1.0f, 2.0f, 3.0f}, .forward = {1.0f, 0.0f, 0.0f}, .tangent = 0.9f};
            f32                 begin = 0.1f;
            for (u32 i = 0; i < 4; ++i) {
                const f32 end = get_cascade_end(i, 4, 150.0f);
                EXPECT_GT(end, begin);
                const Sphere bounds = get_cascade_bounds(camera, begin, end);
                for (const f32 distance : {begin, end}) {
                    const Vec3 corner = camera.position + Vec3(distance, distance * camera.tangent, 0.0f);
                    EXPECT_LE(math::length(corner - bounds.center), bounds.radius * 1.001f);
                }

                begin = end;
            }

            EXPECT_NEAR(begin, 150.0f, 0.01f);
        }

    } // namespace
} // namespace wmoge::render::detail
