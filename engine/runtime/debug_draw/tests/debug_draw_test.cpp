// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_draw/debug_draw.hpp>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/execution_context.hpp>
    #include <wmoge/core/memory/allocation_tracker.hpp>
    #include <wmoge/core/memory/system_allocator.hpp>
    #include <wmoge/math/projection.hpp>
    #include <wmoge/math/quat.hpp>

    #include <gtest/gtest.h>

    #include <cmath>
    #include <numbers>
    #include <thread>
    #include <vector>

namespace wmoge::debug_draw {

    namespace {

        constexpr f32 PI = std::numbers::pi_v<f32>;

        class DebugDrawTest : public ::testing::Test {
        protected:
            void SetUp() override { ASSERT_TRUE(m_draw.reserve({.max_lines = 64, .max_shapes = 16, .max_texts = 4})); }

            /** @brief Run a list that draws one line for each given x. */
            void run(DrawList list, std::initializer_list<f32> values, f32 duration = 0.0f) {
                m_draw.begin_list(list);
                draw(values, duration);
                m_draw.end_list(list);
            }

            void draw(std::initializer_list<f32> values, f32 duration = 0.0f) {
                for (const f32 value : values) {
                    m_draw.line({value, 0.0f, 0.0f}, {}, {.duration = duration});
                }
            }

            [[nodiscard]] std::vector<f32> get_values() const {
                std::vector<f32> values;
                for (const DebugLine& line : m_draw.get_lines()) {
                    values.push_back(line.start.x);
                }

                return values;
            }

            [[nodiscard]] Vec3 transform(usize shape, const Vec3& point) const {
                return math::transform_point(m_draw.get_shapes()[shape].world_from_shape, point);
            }

            SystemAllocator m_allocator;
            DebugDraw       m_draw{m_allocator};
        };

        using Values = std::vector<f32>;

    #define EXPECT_POINT(actual, x, y, z) EXPECT_TRUE(math::is_near(actual, Vec3(x, y, z), 1e-4f))

        TEST_F(DebugDrawTest, KeepsStyleOfLines) {
            m_draw.line(
                {1.0f, 2.0f, 3.0f},
                {4.0f, 5.0f, 6.0f},
                {.color = {1, 2, 3, 4}, .width = 3.0f, .depth = DepthMode::Always, .is_pixel_size = true}
            );
            ASSERT_EQ(m_draw.get_lines().size(), 1u);
            const DebugLine& line = m_draw.get_lines()[0];
            EXPECT_EQ(line.start, Vec3(1.0f, 2.0f, 3.0f));
            EXPECT_EQ(line.end, Vec3(4.0f, 5.0f, 6.0f));
            EXPECT_EQ(line.color, (ColorSrgb8{1, 2, 3, 4}));
            EXPECT_EQ(line.width, 3.0f);
            EXPECT_EQ(line.depth, DepthMode::Always);
            EXPECT_TRUE(line.is_pixel_size);
        }

        TEST_F(DebugDrawTest, BuildsArrowsPolylinesAndMarkersFromLines) {
            m_draw.arrow({}, {0.0f, 0.0f, 10.0f});
            ASSERT_EQ(m_draw.get_lines().size(), 5u);
            for (const DebugLine& line : m_draw.get_lines().subspan(1)) {
                EXPECT_POINT(line.start, 0.0f, 0.0f, 10.0f);
                EXPECT_NEAR(line.end.z, 8.0f, 1e-4f);
                EXPECT_NEAR(std::hypot(line.end.x, line.end.y), 0.8f, 1e-4f);
            }

            const Vec3 points[] = {{1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}};
            m_draw.polyline(points);
            m_draw.polyline({points, 1});
            m_draw.polyline({});
            ASSERT_EQ(m_draw.get_lines().size(), 7u);
            EXPECT_EQ(m_draw.get_lines()[6].start, points[1]);
            EXPECT_EQ(m_draw.get_lines()[6].end, points[2]);

            const Affine3 transform(
                Mat3({3.0f, 0.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 3.0f}),
                {5.0f, 0.0f, 0.0f}
            );
            m_draw.axes(transform, 2.0f);
            ASSERT_EQ(m_draw.get_lines().size(), 10u);
            EXPECT_POINT(m_draw.get_lines()[7].end, 7.0f, 0.0f, 0.0f);
            EXPECT_POINT(m_draw.get_lines()[9].end, 5.0f, 0.0f, 2.0f);
            EXPECT_GT(m_draw.get_lines()[8].color.g, m_draw.get_lines()[8].color.r);

            m_draw.grid(transform, 1.0f, 4);
            ASSERT_EQ(m_draw.get_lines().size(), 20u);
            EXPECT_POINT(m_draw.get_lines()[10].start, -1.0f, 0.0f, -6.0f);
            m_draw.grid(transform, 1.0f, 0);
            m_draw.arrow({}, {}); // Without a direction, there is only the line.
            EXPECT_EQ(m_draw.get_lines().size(), 21u);
        }

        TEST_F(DebugDrawTest, PlacesRoundShapes) {
            m_draw.sphere({1.0f, 0.0f, 0.0f}, 2.0f, {.fill = true});
            m_draw.cylinder({0.0f, 1.0f, 0.0f}, {0.0f, 5.0f, 0.0f}, 0.5f);
            m_draw.circle({}, {0.0f, 0.0f, -4.0f}, 3.0f);
            m_draw.point({1.0f, 1.0f, 1.0f}, 4.0f, {.is_pixel_size = true});
            const Span<const DebugShape> shapes = m_draw.get_shapes();
            ASSERT_EQ(shapes.size(), 4u);
            EXPECT_EQ(shapes[0].kind, ShapeKind::Sphere);
            EXPECT_TRUE(shapes[0].is_filled);
            EXPECT_POINT(transform(0, {0.0f, 1.0f, 0.0f}), 1.0f, 2.0f, 0.0f);

            EXPECT_EQ(shapes[1].kind, ShapeKind::Cylinder);
            EXPECT_EQ(shapes[1].taper, 1.0f);
            EXPECT_POINT(transform(1, {0.0f, 0.0f, -1.0f}), 0.0f, 1.0f, 0.0f);
            EXPECT_POINT(transform(1, {0.0f, 0.0f, 1.0f}), 0.0f, 5.0f, 0.0f);
            const Vec3 side = transform(1, {1.0f, 0.0f, 0.0f});
            EXPECT_NEAR(side.y, 3.0f, 1e-4f);
            EXPECT_NEAR(std::hypot(side.x, side.z), 0.5f, 1e-4f);

            EXPECT_EQ(shapes[2].kind, ShapeKind::Circle);
            EXPECT_NEAR(math::length(transform(2, {0.0f, 1.0f, 0.0f})), 3.0f, 1e-4f);
            EXPECT_NEAR(transform(2, {0.0f, 1.0f, 0.0f}).z, 0.0f, 1e-4f);

            EXPECT_TRUE(shapes[3].is_filled && shapes[3].is_pixel_size);
            EXPECT_POINT(transform(3, {1.0f, 0.0f, 0.0f}), 3.0f, 1.0f, 1.0f);
        }

        TEST_F(DebugDrawTest, BuildsCapsules) {
            m_draw.capsule({}, {0.0f, 4.0f, 0.0f}, 1.0f);
            m_draw.capsule({1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 1.0f);
            const Span<const DebugShape> shapes = m_draw.get_shapes();
            ASSERT_EQ(shapes.size(), 4u);
            EXPECT_EQ(shapes[0].kind, ShapeKind::Cylinder);
            EXPECT_EQ(shapes[1].kind, ShapeKind::Hemisphere);
            EXPECT_POINT(transform(1, {0.0f, 0.0f, 1.0f}), 0.0f, -1.0f, 0.0f);
            EXPECT_POINT(transform(2, {0.0f, 0.0f, 1.0f}), 0.0f, 5.0f, 0.0f);
            EXPECT_EQ(shapes[3].kind, ShapeKind::Sphere);
            for (const DebugShape& shape : shapes) {
                EXPECT_GT(math::determinant(shape.world_from_shape), 0.0f); // Mirrored surfaces would face inside.
            }
        }

        TEST_F(DebugDrawTest, PlacesConesByTip) {
            m_draw.cone({0.0f, 1.0f, 0.0f}, {5.0f, 0.0f, 0.0f}, 2.0f, PI * 0.5f);
            m_draw.cone({}, {}, 2.0f, 1.0f); // Has no direction.
            ASSERT_EQ(m_draw.get_shapes().size(), 1u);
            EXPECT_EQ(m_draw.get_shapes()[0].kind, ShapeKind::Cylinder);
            EXPECT_EQ(m_draw.get_shapes()[0].taper, 0.0f);
            EXPECT_POINT(transform(0, {0.0f, 0.0f, -1.0f}), 0.0f, 1.0f, 0.0f);
            const Vec3 edge = transform(0, {1.0f, 0.0f, 1.0f});
            EXPECT_NEAR(edge.x, 2.0f, 1e-4f);
            EXPECT_NEAR(std::hypot(edge.y - 1.0f, edge.z), 2.0f, 1e-4f);
        }

        TEST_F(DebugDrawTest, PlacesBoxes) {
            m_draw.box(Aabb{{1.0f, 2.0f, 3.0f}, {3.0f, 6.0f, 9.0f}});
            m_draw.box(Aabb{});
            const Quat rotation = math::from_axis_angle({0.0f, 1.0f, 0.0f}, PI * 0.5f);
            m_draw.box(Affine3(math::to_mat3(rotation), {10.0f, 0.0f, 0.0f}), {1.0f, 2.0f, 3.0f});
            ASSERT_EQ(m_draw.get_shapes().size(), 2u);
            EXPECT_POINT(transform(0, {-1.0f, -1.0f, -1.0f}), 1.0f, 2.0f, 3.0f);
            EXPECT_POINT(transform(0, {1.0f, 1.0f, 1.0f}), 3.0f, 6.0f, 9.0f);
            EXPECT_POINT(transform(1, {1.0f, 1.0f, 1.0f}), 13.0f, 2.0f, -1.0f);
        }

        TEST_F(DebugDrawTest, ShowsFrustums) {
            // Cameras look along -z. With 90 degrees, the half size equals the distance.
            const Affine3 view   = math::inverse_rigid(Affine3(Mat3(), {0.0f, 0.0f, 5.0f}));
            const auto    corner = [&](usize shape, f32 x, f32 y, f32 z) {
                const f32 scale = z < 0.0f ? m_draw.get_shapes()[shape].taper : 1.0f;
                return transform(shape, {x * scale, y * scale, z});
            };
            m_draw.frustum(math::perspective_infinite(PI * 0.5f, 2.0f, 0.5f) * view, 10.5f);
            m_draw.frustum(math::perspective(PI * 0.5f, 1.0f, 1.0f, 4.0f) * view, 100.0f);
            m_draw.frustum(math::perspective(PI * 0.5f, 1.0f, 1.0f, 50.0f) * view, 9.0f);
            m_draw.frustum(math::orthographic(6.0f, 4.0f, 1.0f, 11.0f) * view, 5.0f);
            m_draw.frustum(Mat4({}, {}, {}, {}), 5.0f);
            ASSERT_EQ(m_draw.get_shapes().size(), 4u);
            const auto expect = [](const Vec3& actual, const Vec3& expected) {
                EXPECT_TRUE(math::is_near(actual, expected, 0.01f))
                    << actual.x << " " << actual.y << " " << actual.z << ", expected " << expected.z;
            };
            expect(corner(0, 1.0f, 1.0f, -1.0f), {1.0f, 0.5f, 4.5f});
            expect(corner(0, 1.0f, -1.0f, 1.0f), {22.0f, -11.0f, -6.0f});
            expect(corner(1, -1.0f, 1.0f, -1.0f), {-1.0f, 1.0f, 4.0f});
            expect(corner(1, 1.0f, 1.0f, 1.0f), {4.0f, 4.0f, 1.0f});
            expect(corner(2, 1.0f, 1.0f, 1.0f), {10.0f, 10.0f, -5.0f});
            expect(corner(3, 1.0f, 1.0f, -1.0f), {3.0f, 2.0f, 4.0f});
            expect(corner(3, 1.0f, 1.0f, 1.0f), {3.0f, 2.0f, -1.0f});
        }

        TEST_F(DebugDrawTest, CopiesText) {
            {
                const std::string name = "guard";
                m_draw.text({1.0f, 0.0f, 0.0f}, "{} {}", name, 7);
            }

            m_draw.text({}, {.depth = DepthMode::Tested}, "T\xC3\xBCr\n");
            m_draw.text({}, "{}", std::string(100, 'x'));
            m_draw.text({}, "{}", std::string(1'000, 'x'));
            ASSERT_EQ(m_draw.get_texts().size(), 4u);
            EXPECT_EQ(m_draw.get_texts()[0].text.view(), "guard 7");
            EXPECT_EQ(m_draw.get_texts()[0].position.x, 1.0f);
            EXPECT_EQ(m_draw.get_texts()[1].text.view(), "T?r?");
            EXPECT_EQ(m_draw.get_texts()[1].depth, DepthMode::Tested);
            EXPECT_EQ(m_draw.get_texts()[2].text.view(), std::string(63, 'x'));
            EXPECT_EQ(m_draw.get_texts()[3].text.view(), "(too long)");
        }

        TEST_F(DebugDrawTest, KeepsShapesUntilTheirListRunsAgain) {
            m_draw.begin_frame(0.0);
            run(DrawList::Logic, {1.0f});
            run(DrawList::Tick, {2.0f});
            run(DrawList::Tick, {3.0f}); // The second tick replaces the first one.
            run(DrawList::Frame, {4.0f});
            EXPECT_EQ(get_values(), (Values{1.0f, 3.0f, 4.0f}));

            // No tick in this frame.
            m_draw.begin_frame(0.01);
            run(DrawList::Logic, {5.0f});
            run(DrawList::Frame, {6.0f});
            EXPECT_EQ(get_values(), (Values{3.0f, 5.0f, 6.0f}));

            // Paused.
            m_draw.begin_frame(0.01);
            run(DrawList::Frame, {});
            EXPECT_EQ(get_values(), (Values{3.0f, 5.0f}));
        }

        TEST_F(DebugDrawTest, ShowsShapesOutsideOfListsForOneFrame) {
            draw({1.0f}); // Before the first frame.
            m_draw.begin_frame(0.0);
            draw({2.0f}); // Panel.
            run(DrawList::Tick, {});
            draw({3.0f});
            run(DrawList::Frame, {});
            EXPECT_EQ(get_values(), (Values{1.0f, 2.0f, 3.0f}));

            draw({4.0f}); // Between frames.
            m_draw.begin_frame(0.0);
            run(DrawList::Frame, {});
            EXPECT_EQ(get_values(), (Values{4.0f}));
            m_draw.begin_frame(0.0);
            EXPECT_TRUE(get_values().empty());
        }

        TEST_F(DebugDrawTest, KeepsShapesForTheirDuration) {
            m_draw.begin_frame(1.0);
            run(DrawList::Tick, {1.0f}, 0.5f);
            run(DrawList::Tick, {2.0f}, 0.001f);
            draw({3.0f}, 0.5f);
            m_draw.begin_frame(1.25);
            run(DrawList::Frame, {});
            EXPECT_EQ(get_values(), (Values{1.0f, 2.0f, 3.0f})); // The tick has not run again.
            run(DrawList::Tick, {});
            EXPECT_EQ(get_values(), (Values{1.0f, 3.0f}));
            for (u32 i = 0; i < 100; ++i) {
                m_draw.begin_frame(1.25); // Time stands still while paused.
            }

            EXPECT_EQ(get_values(), (Values{1.0f, 3.0f}));
            m_draw.begin_frame(1.5);
            EXPECT_TRUE(get_values().empty());
        }

        TEST_F(DebugDrawTest, DropsAndCountsWhatDoesNotFit) {
            m_draw.begin_frame(0.0);
            m_draw.begin_list(DrawList::Frame);
            for (u32 i = 0; i < 100; ++i) {
                m_draw.line({static_cast<f32>(i), 0.0f, 0.0f}, {});
            }

            m_draw.end_list(DrawList::Frame);
            EXPECT_EQ(m_draw.get_lines().size(), 64u);
            EXPECT_EQ(m_draw.get_lines()[63].start.x, 63.0f);
            m_draw.begin_frame(0.0);
            EXPECT_EQ(m_draw.get_dropped_count(), 36u);
            run(DrawList::Frame, {1.0f});
            EXPECT_EQ(get_values(), Values{1.0f});
            m_draw.begin_frame(0.0);
            EXPECT_EQ(m_draw.get_dropped_count(), 0u);
        }

        TEST(DebugDraw, IgnoresEverythingWithoutMemory) {
            SystemAllocator allocator;
            DebugDraw       draw(allocator);
            const u64       sequence = memory::get_allocation_sequence();
            draw.begin_frame(0.0);
            draw.line({}, {});
            draw.sphere({}, 1.0f);
            draw.text({}, "{}", 1);
            draw.begin_frame(0.0);
            EXPECT_TRUE(draw.get_lines().empty() && draw.get_shapes().empty() && draw.get_texts().empty());
            EXPECT_EQ(draw.get_dropped_count(), 0u);
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }

        TEST(DebugDraw, DrawsFromManyThreads) {
            constexpr u32   THREADS = 8;
            constexpr u32   COUNT   = 1'000;
            SystemAllocator allocator;
            DebugDraw       draw(allocator);
            ASSERT_TRUE(draw.reserve({.max_lines = 10'000, .max_shapes = 5'000, .max_texts = 1'024}));
            const DebugDraw&         shared = draw;
            std::vector<std::thread> threads;
            for (u32 thread = 0; thread < THREADS; ++thread) {
                threads.emplace_back([&shared, thread] {
                    for (u32 i = 0; i < COUNT; ++i) {
                        const f32 id = static_cast<f32>(thread * COUNT + i);
                        shared.line({id, id, id}, {-id, 0.0f, 0.0f});
                        shared.sphere({id, id, id}, id);
                        shared.text({id, 0.0f, 0.0f}, "{}", id);
                    }
                });
            }

            for (std::thread& thread : threads) {
                thread.join();
            }

            std::vector<u32> found(THREADS * COUNT);
            ASSERT_EQ(draw.get_lines().size(), found.size());
            for (const DebugLine& line : draw.get_lines()) {
                ASSERT_TRUE(
                    line.start.x == line.start.y && line.start.x == line.start.z && line.start.x == -line.end.x
                );
                ++found[static_cast<usize>(line.start.x)];
            }

            EXPECT_EQ(found, std::vector<u32>(found.size(), 1u));
            EXPECT_EQ(draw.get_shapes().size(), 5'000u);
            for (const DebugShape& shape : draw.get_shapes()) {
                ASSERT_EQ(shape.world_from_shape.rows[0].x, shape.world_from_shape.rows[0].w);
            }

            for (const DebugText& text : draw.get_texts()) {
                ASSERT_EQ(text.text.view(), format<16>("{}", text.position.x).view());
            }

            draw.begin_frame(0.0);
            EXPECT_EQ(draw.get_dropped_count(), 3'000u + 8'000u - 1'024u);
        }

    #if WG_ENABLE_ASSERTS && GTEST_HAS_DEATH_TEST
        TEST(DebugDrawDeathTest, RejectsBackgroundTasks) {
            SystemAllocator      allocator;
            const DebugDraw      draw(allocator);
            const ExecutionScope scope({.allow_frame_data = false});
            EXPECT_DEATH(draw.line({}, {}), "");
        }

        TEST(DebugDrawDeathTest, RejectsPixelSizeForShapesOfSeveralParts) {
            SystemAllocator allocator;
            const DebugDraw draw(allocator);
            EXPECT_DEATH(draw.arrow({}, {1.0f, 0.0f, 0.0f}, {.is_pixel_size = true}), "");
        }
    #endif

    } // namespace

} // namespace wmoge::debug_draw

#endif
