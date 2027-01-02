// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/debug_draw/debug_draw.hpp>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;

        class DebugPassesTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.target = target}).value();
                ASSERT_TRUE(m_draw.reserve({.max_lines = 1'024, .max_shapes = 256, .max_texts = 16}));
            }

            /** @brief Draw the shapes that were added since the last call. */
            [[nodiscard]] Image render_shapes() {
                m_scene->get_write_packet()
                    .set_debug_shapes(m_draw.get_lines(), m_draw.get_shapes(), m_draw.get_texts());
                Image image = render(m_renderer);
                m_draw.begin_frame(0.0);
                m_draw.begin_frame(0.0);
                return image;
            }

            /** @brief Cover the left half of the image in front of the origin. */
            void add_wall() {
                const auto black =
                    create_material({.shading = ShadingModel::Unlit}, {.base_color = {0.0f, 0.0f, 0.0f}});
                add(create_mesh(make_quad()),
                    black,
                    {math::to_affine({.translation = {-10.0f, 0.0f, 1.0f}, .scale = {10.0f, 10.0f, 1.0f}})});
            }

            [[nodiscard]] static u32 count_pixels(const Image& image) {
                u32 count = 0;
                for (const Image::Pixel& pixel : image.pixels) {
                    count += pixel.r + pixel.g + pixel.b > 0 ? 1 : 0;
                }

                return count;
            }

            RendererHandle        m_renderer;
            debug_draw::DebugDraw m_draw{m_allocator};
        };

        TEST_F(DebugPassesTest, LinesHaveColorAndWidthInPixels) {
            m_draw.line({-100.0f, 0.0f, 0.0f}, {100.0f, 0.0f, 0.0f}, {.color = {200, 100, 0}, .width = 4.0f});
            const Image image = render_shapes();
            image.save("debug_line");
            const auto pixel = image.get(CENTER, CENTER);
            EXPECT_NEAR(pixel.r, 200, 1) << "Exposure and tone mapping must not change the color";
            EXPECT_NEAR(pixel.g, 100, 1);
            EXPECT_EQ(count_pixels(image), SIZE * 4);

            // The same width further away, and a line that starts behind the camera.
            m_draw.line({-1000.0f, 0.0f, -50.0f}, {1000.0f, 0.0f, -50.0f}, {.width = 4.0f});
            EXPECT_EQ(count_pixels(render_shapes()), SIZE * 4);
            m_draw.line({0.0f, -1.0f, 50.0f}, {0.0f, 0.0f, 0.0f}, {.width = 2.0f});
            const Image behind = render_shapes();
            EXPECT_GT(behind.get(CENTER, SIZE - 2).r, 200);
            EXPECT_EQ(behind.get(CENTER, 2).r, 0);
            EXPECT_EQ(count_pixels(render_shapes()), 0u);
        }

        TEST_F(DebugPassesTest, DepthModesBehaveDifferentlyBehindAWall) {
            add_wall();
            const auto draw = [&](debug_draw::DepthMode mode) {
                m_draw.line({-100.0f, 0.0f, 0.0f}, {100.0f, 0.0f, 0.0f}, {.width = 4.0f, .depth = mode});
                return render_shapes();
            };
            constexpr u32 HIDDEN = 20;
            constexpr u32 OPEN   = SIZE - 20;
            const Image   tested = draw(debug_draw::DepthMode::Tested);
            EXPECT_EQ(tested.get(HIDDEN, CENTER).r, 0);
            EXPECT_EQ(tested.get(OPEN, CENTER).r, 255);
            const Image dimmed = draw(debug_draw::DepthMode::Dimmed);
            dimmed.save("debug_dimmed");
            EXPECT_NEAR(dimmed.get(HIDDEN, CENTER).r, 64, 2);
            EXPECT_EQ(dimmed.get(OPEN, CENTER).r, 255);
            EXPECT_EQ(draw(debug_draw::DepthMode::Always).get(HIDDEN, CENTER).r, 255);

            // A line on the wall is visible.
            m_draw.line(
                {-100.0f, 0.0f, 1.0f},
                {-1.0f, 0.0f, 1.0f},
                {.width = 4.0f, .depth = debug_draw::DepthMode::Tested}
            );
            EXPECT_EQ(render_shapes().get(HIDDEN, CENTER).r, 255);
        }

        TEST_F(DebugPassesTest, ShapesHaveOutlinesAndSurfaces) {
            const debug_draw::DrawStyle style{.color = {0, 255, 0}, .fill = true};
            m_draw.sphere({}, 1.0f, style);
            const Image sphere = render_shapes();
            sphere.save("debug_sphere");
            const u32 inside = CENTER + 9;
            EXPECT_GT(sphere.get(inside, inside).g, 60) << "The surface is filled";
            EXPECT_LT(sphere.get(inside, inside).g, 250);
            EXPECT_EQ(sphere.get(4, 4).g, 0);

            m_draw.box(Affine3(), {1.0f, 1.0f, 1.0f}, {.color = {0, 255, 0}});
            m_draw.cylinder({-2.0f, 0.5f, 0.0f}, {-2.0f, 2.0f, 0.0f}, 0.5f, style);
            m_draw.capsule({2.0f, 0.5f, 0.0f}, {2.0f, 2.0f, 0.0f}, 0.4f, style);
            m_draw.cone({-2.0f, -0.5f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1.5f, 0.8f, style);
            m_draw.axes(make_translation({2.0f, -1.5f, 0.0f}), 1.0f);
            const Image shapes = render_shapes();
            shapes.save("debug_shapes");
            EXPECT_EQ(shapes.get(CENTER, CENTER).g, 0) << "Only outlines";
            EXPECT_GT(count_pixels(shapes), 1'000u);

            // A size in pixels does not depend on the distance.
            u32 counts[2] = {};
            for (u32 i = 0; i < 2; ++i) {
                m_draw.point({0.0f, 0.0f, i == 0 ? 0.0f : -20.0f}, 20.0f, {.is_pixel_size = true});
                counts[i] = count_pixels(render_shapes());
            }

            EXPECT_GT(counts[0], 10u);
            EXPECT_NEAR(counts[0], counts[1], 4);
        }

        TEST_F(DebugPassesTest, TextStandsAbovePositions) {
            m_draw.text({}, "HI {}", 7);
            const Image image = render_shapes();
            image.save("debug_text");
            u32 above = 0;
            for (u32 y = 0; y < SIZE; ++y) {
                for (u32 x = 0; x < SIZE; ++x) {
                    const bool is_set = image.get(x, y).r > 0;
                    above += is_set ? 1 : 0;
                    EXPECT_TRUE(!is_set || (x >= CENTER - 16 && x < CENTER + 16 && y >= CENTER - 16 && y < CENTER));
                }
            }

            EXPECT_GT(above, 40u);
        }

        TEST_F(DebugPassesTest, MenuCoversTheFinishedImage) {
            const debug_ui::DebugQuad quads[] = {
                {.position = 10 | 20u << 16, .size = 30 | 40u << 16, .color = 0xFF0080FF},
                {.position = 60 | 20u << 16, .size = 8 | 16u << 16, .color = 0xFFFFFFFF, .glyph = 'H'},
            };
            m_debug_quads     = quads;
            const Image image = render(m_renderer);
            image.save("debug_menu");
            const auto pixel = image.get(10, 20);
            EXPECT_EQ(pixel.r, 255);
            EXPECT_EQ(pixel.g, 128);
            EXPECT_EQ(pixel.b, 0);
            EXPECT_EQ(image.get(39, 59).r, 255);
            EXPECT_EQ(image.get(40, 60).r, 0);
            u32 letter = 0;
            for (u32 y = 20; y < 36; ++y) {
                for (u32 x = 60; x < 68; ++x) {
                    letter += image.get(x, y).r == 255 ? 1 : 0;
                }
            }

            EXPECT_GT(letter, 15u);
            EXPECT_LT(letter, 80u);
        }

    } // namespace
} // namespace wmoge::render::test

#endif
