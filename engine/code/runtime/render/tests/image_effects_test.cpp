// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <algorithm>
#include <cmath>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;

        [[nodiscard]] i32 get_brightness(const Image::Pixel& pixel) {
            return pixel.r + pixel.g + pixel.b;
        }

        /** @brief Return the average difference of all channels. */
        [[nodiscard]] f64 get_difference(const Image& lhs, const Image& rhs) {
            f64 sum = 0.0;
            for (usize i = 0; i < lhs.pixels.size(); ++i) {
                const Image::Pixel& a = lhs.pixels[i];
                const Image::Pixel& b = rhs.pixels[i];
                sum += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
            }

            return sum / static_cast<f64>(lhs.pixels.size() * 3);
        }

        /** @brief Return the average square of all differences, which counts wrong edges more than small errors. */
        [[nodiscard]] f64 get_squared_difference(const Image& lhs, const Image& rhs) {
            f64 sum = 0.0;
            for (usize i = 0; i < lhs.pixels.size(); ++i) {
                const f64 difference = get_brightness(lhs.pixels[i]) - get_brightness(rhs.pixels[i]);
                sum += difference * difference;
            }

            return sum / static_cast<f64>(lhs.pixels.size());
        }

        [[nodiscard]] i32 get_largest_difference(const Image& lhs, const Image& rhs) {
            i32 largest = 0;
            for (usize i = 0; i < lhs.pixels.size(); ++i) {
                const Image::Pixel& a = lhs.pixels[i];
                const Image::Pixel& b = rhs.pixels[i];
                largest = std::max({largest, std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
            }

            return largest;
        }

        [[nodiscard]] f64 get_average(const Image& image) {
            f64 sum = 0.0;
            for (const Image::Pixel& pixel : image.pixels) {
                sum += get_brightness(pixel);
            }

            return sum / static_cast<f64>(image.pixels.size() * 3);
        }

        class ImageEffectsTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                m_renderer = create_renderer();
                m_cube     = create_mesh(make_cube());
                m_sphere   = create_mesh(make_sphere());
            }

            RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc = ImageTest::get_system_desc();
                desc.live_settings    = &m_live_settings;
                return desc;
            }

            [[nodiscard]] RendererHandle create_renderer() {
                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                return m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
            }

            [[nodiscard]] Image render_several(u32 count) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                }

                return image;
            }

            [[nodiscard]] Handle<MaterialInstance>
            create_color(const Color& color, ShadingModel shading = ShadingModel::Lit, f32 roughness = 0.9f) {
                return create_material({.shading = shading}, {.base_color = color, .roughness = roughness});
            }

            /** @brief Add a floor, a wall and a few objects under a low sun. */
            void add_room() {
                const auto gray = create_color({0.6f, 0.6f, 0.6f});
                add(m_cube, gray, math::to_affine({.translation = {0.0f, -2.0f, 0.0f}, .scale = {8.0f, 0.2f, 8.0f}}));
                add(m_cube, gray, math::to_affine({.translation = {0.0f, 0.0f, -3.0f}, .scale = {8.0f, 8.0f, 0.2f}}));
                for (i32 i = 0; i < 6; ++i) {
                    const auto    x     = static_cast<f32>(i);
                    const Color   color = {0.9f, 0.2f + 0.12f * x, 0.9f - 0.15f * x};
                    const Affine3 place = math::to_affine({
                        .translation = {x * 0.9f - 2.2f, -1.2f + 0.5f * static_cast<f32>(i % 2), -1.0f - 0.2f * x},
                        .rotation    = math::from_axis_angle(math::normalize(Vec3(0.3f, 1.0f, 0.1f * x)), 0.5f * x),
                        .scale       = {0.8f, 0.8f, 0.8f},
                    });
                    add(i % 3 == 0 ? m_sphere : m_cube, create_color(color, ShadingModel::Lit, 0.4f), place);
                }

                m_scene->get_write_packet().set_sun(
                    {.direction = math::normalize(Vec3(-0.6f, -0.7f, -0.8f)), .intensity = 4.0f, .casts_shadow = false}
                    // Its samples change in every frame.
                );
                m_scene->get_write_packet().set_environment(
                    {.ambient_color = {0.6f, 0.8f, 1.0f}, .ambient_intensity = 0.7f}
                );
            }

            RendererSettings m_live_settings;
            RendererHandle   m_renderer;
            Handle<Mesh>     m_cube;
            Handle<Mesh>     m_sphere;
        };

        TEST_F(ImageEffectsTest, TaaSmoothsEdgesWithoutMovingThem) {
            add_room();
            const Image sharp            = render_several(2);
            m_live_settings.render_scale = 2.0f;
            const Image reference        = render_several(2);
            m_live_settings.render_scale = 1.0f;
            m_post_process.anti_aliasing = AntiAliasing::Taa;
            const Image first            = render_several(1);
            const Image smooth           = render_several(40);
            sharp.save("taa_off");
            reference.save("taa_reference");
            smooth.save("taa_on");
            EXPECT_LT(get_difference(first, reference), 4.0) << "The first image has no history";
            EXPECT_LT(get_squared_difference(smooth, reference), get_squared_difference(sharp, reference) * 0.5);

            Image previous = smooth;
            for (u32 i = 0; i < 8; ++i) {
                const Image next = render(m_renderer);
                EXPECT_LE(get_largest_difference(previous, next), 12) << "Edges flicker";
                EXPECT_LT(get_difference(previous, next), 0.3);
                previous = next;
            }
        }

        TEST_F(ImageEffectsTest, TaaLeavesNoGhosts) {
            const auto           white  = create_color({2.0f, 2.0f, 2.0f}, ShadingModel::Unlit);
            const InstanceHandle object = add(m_cube, white, make_translation({-2.0f, 0.0f, 0.0f}));
            add(m_cube,
                create_color({0.05f, 0.05f, 0.08f}, ShadingModel::Unlit),
                math::to_affine({.translation = {0.0f, 0.0f, -3.0f}, .scale = {20.0f, 20.0f, 0.1f}}));
            m_post_process.anti_aliasing = AntiAliasing::Taa;
            Image     image              = render_several(8);
            const i32 background         = get_brightness(image.get(CENTER, 8));
            for (u32 i = 1; i <= 16; ++i) {
                const f32 x = -2.0f + 0.2f * static_cast<f32>(i);
                ASSERT_TRUE(
                    m_scene->get_write_packet().get_writer().set_transform(object, make_translation({x, 0.0f, 0.0f}))
                );
                image = render(m_renderer);

                // The cube is 2 m wide. Everything behind it shows the wall again.
                const f32 pixels_per_meter =
                    static_cast<f32>(SIZE) * 0.5f / (std::tan(m_camera.vertical_fov * 0.5f) * 4.0f);
                const i32 edge = static_cast<i32>(static_cast<f32>(CENTER) + (x - 1.0f) * pixels_per_meter) - 3;
                for (i32 column = std::max(edge - 30, 0); column < edge; ++column) {
                    EXPECT_NEAR(get_brightness(image.get(static_cast<u32>(column), CENTER)), background, 12)
                        << "Frame " << i << ", column " << column;
                }
            }

            image.save("taa_ghosts");
        }

        TEST_F(ImageEffectsTest, TaaFollowsTheCamera) {
            add_room();
            m_scene->get_write_packet().set_environment({.ambient_intensity = 1.0f});
            m_post_process.anti_aliasing = AntiAliasing::Taa;
            static_cast<void>(render_several(16));
            Image moving;
            for (u32 i = 0; i < 20; ++i) {
                const f32 angle            = 0.02f * static_cast<f32>(i);
                m_camera.world_from_camera = math::to_affine({
                    .translation = {3.0f * std::sin(angle), 0.1f * std::sin(5.0f * angle), 5.0f},
                    .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, angle),
                });
                moving                     = render(m_renderer);
            }

            const Image standing = render_several(40);
            moving.save("taa_moving");
            standing.save("taa_standing");
            EXPECT_LT(get_difference(moving, standing), 2.5);

            // A cut and another exposure show nothing of the old image.
            m_camera.world_from_camera = make_translation({0.0f, 0.5f, 4.0f});
            m_post_process.exposure.ev = 2.0f;
            m_is_cut                   = true;
            const Image cut            = render(m_renderer);
            m_renderer                 = create_renderer();
            m_time.seconds             = 0.0;
            for (u32 i = 0; i < 7; ++i) {
                static_cast<void>(render(m_renderer)); // The same offset of the camera again.
            }

            m_is_cut = true;
            EXPECT_EQ(get_largest_difference(cut, render(m_renderer)), 0);
        }

        TEST_F(ImageEffectsTest, ExposureChangesLeaveNoTraces) {
            add_room();
            m_post_process.anti_aliasing = AntiAliasing::Taa;
            const Image before           = render_several(24);
            m_post_process.exposure.ev   = -3.0f;
            const Image bright           = render(m_renderer);
            const Image later            = render_several(24);
            EXPECT_GT(get_average(bright), get_average(before) + 20.0);
            EXPECT_LT(get_difference(bright, later), 1.5);
        }

        TEST_F(ImageEffectsTest, AutomaticExposureStaysWithinItsLimits) {
            add(m_cube,
                create_color({0.18f, 0.18f, 0.18f}, ShadingModel::Unlit),
                math::to_affine({.translation = {}, .scale = {20.0f, 20.0f, 0.1f}}));
            m_post_process.exposure            = {.min_ev = -4.0f, .max_ev = 10.0f, .mode = ExposureMode::Automatic};
            m_post_process.exposure.speed_up   = 2.0f;
            m_post_process.exposure.speed_down = 2.0f;

            // A new view takes the right exposure in its first image. 0.18 nits are EV 0.5.
            const Image first = render_several(1);
            const i32   gray  = get_brightness(first.get(CENTER, CENTER)) / 3;
            EXPECT_NEAR(gray, 95, 20);
            EXPECT_LE(get_largest_difference(first, render_several(3)), 2);
#if WG_ENABLE_NON_RETAIL
            m_system->get_debug_view().view = DebugView::Histogram;
            render(m_renderer).save("histogram");
            m_system->get_debug_view().view = DebugView::None;
#endif

            // A darker place gets brighter only slowly and never above the limit.
            m_post_process.exposure.min_ev = 2.0f;
            const Image step               = render_several(2);
            EXPECT_LT(get_largest_difference(first, step), 12);
            m_time.delta     = 1.0f;
            const Image dark = render_several(4);
            EXPECT_LT(get_brightness(dark.get(CENTER, CENTER)) / 3, gray - 20);
            m_post_process.exposure = {.ev = 2.0f};
            EXPECT_LE(get_largest_difference(dark, render_several(1)), 2) << "The limit must act like a fixed exposure";
        }

        TEST_F(ImageEffectsTest, BloomSpreadsBrightLight) {
            add(m_cube,
                create_color({60.0f, 40.0f, 20.0f}, ShadingModel::Unlit),
                math::to_affine({.translation = {}, .scale = {0.4f, 0.4f, 0.4f}}));
            const Image off               = render_several(1);
            m_post_process.bloom.strength = 0.1f;
            const Image on                = render_several(1);
            on.save("bloom");
            EXPECT_EQ(get_brightness(off.get(CENTER + 20, CENTER)), 0);
            EXPECT_GT(get_brightness(on.get(CENTER + 20, CENTER)), 60);
            EXPECT_GT(get_brightness(on.get(CENTER + 20, CENTER)), get_brightness(on.get(CENTER + 50, CENTER)));
            EXPECT_NEAR(get_brightness(on.get(CENTER + 20, CENTER)), get_brightness(on.get(CENTER - 21, CENTER)), 6)
                << "The glow must be centered";
        }

        TEST_F(ImageEffectsTest, AmbientOcclusionDarkensOnlyBouncedLight) {
            const auto white = create_color({0.8f, 0.8f, 0.8f});
            add(m_cube, white, math::to_affine({.translation = {0.0f, 0.0f, -1.0f}, .scale = {20.0f, 20.0f, 0.1f}}));
            add(m_cube, white, math::to_affine({.translation = {0.0f, -1.0f, 0.0f}, .scale = {20.0f, 0.1f, 2.0f}}));
            m_scene->get_write_packet().set_environment({.ambient_intensity = 1.0f});
            const Image off                  = render_several(1);
            m_post_process.ambient_occlusion = {.strength = 1.0f, .radius = 1.0f};
            const Image on                   = render_several(1);
            on.save("occlusion");
            const u32 corner = 81; // Just above the edge between the wall and the floor.
            EXPECT_LT(get_brightness(on.get(CENTER, corner)), get_brightness(off.get(CENTER, corner)) - 20);
            EXPECT_NEAR(get_brightness(on.get(CENTER, 20)), get_brightness(off.get(CENTER, 20)), 9)
                << "A flat wall must stay bright";

            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.0f});
            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(0.0f, -1.0f, -1.0f)), .intensity = 3.0f}
            );
            const Image sun_on                        = render_several(1);
            m_post_process.ambient_occlusion.strength = 0.0f;
            EXPECT_EQ(get_largest_difference(sun_on, render_several(1)), 0);
        }

        TEST_F(ImageEffectsTest, RenderScaleKeepsTheImage) {
            add_room();
            m_post_process.anti_aliasing = AntiAliasing::Taa;
            const Image full             = render_several(24);
            for (const f32 scale : {0.5f, 0.77f, 1.5f}) {
                m_live_settings.render_scale = scale;
                const Image scaled           = render_several(24);
                scaled.save(scale < 0.6f ? "scale_half" : scale < 1.0f ? "scale_77" : "scale_150");
                EXPECT_LT(get_difference(full, scaled), 4.0) << "Scale " << scale;
            }

#if WG_ENABLE_NON_RETAIL
            for (const DebugView view : {DebugView::Normal, DebugView::RejectedHistory, DebugView::Wireframe}) {
                m_live_settings.render_scale    = 1.0f;
                m_system->get_debug_view().view = view;
                const Image large               = render_several(2);
                m_live_settings.render_scale    = 0.5f;
                EXPECT_LT(get_difference(large, render_several(2)), 25.0) << to_string(view);
            }
#endif
        }

        TEST_F(ImageEffectsTest, GradesColors) {
            add(m_cube, create_color({0.6f, 0.2f, 0.1f}, ShadingModel::Unlit), {});
            const Image::Pixel neutral = render_several(1).get(CENTER, CENTER);
            EXPECT_GT(neutral.r, neutral.g + 40);

            m_post_process.tone_mapping.saturation = 0.0f;
            const Image::Pixel gray                = render_several(1).get(CENTER, CENTER);
            EXPECT_NEAR(gray.r, gray.b, 2);

            // A table of an artist that swaps red and blue.
            constexpr u32   COUNT = 16;
            std::vector<u8> texels;
            for (u32 green = 0; green < COUNT; ++green) {
                for (u32 blue = 0; blue < COUNT; ++blue) {
                    for (u32 red = 0; red < COUNT; ++red) {
                        for (const u32 value : {blue, green, red, COUNT - 1}) {
                            texels.push_back(static_cast<u8>(value * 255 / (COUNT - 1)));
                        }
                    }
                }
            }

            TextureData data;
            data.desc =
                {.width = COUNT * COUNT, .height = COUNT, .format = TextureFormat::Rgba8, .use = TextureUse::Mask};
            data.mips                   = std::as_bytes(Span<const u8>(texels));
            const Handle<Texture> table = m_system->create_texture(data).value();
            m_post_process.tone_mapping = {.color_table = schema::AssetRef<Texture>(table)};
            const Image::Pixel swapped  = render_several(4).get(CENTER, CENTER);
            EXPECT_NEAR(swapped.b, neutral.r, 2);
            EXPECT_NEAR(swapped.g, neutral.g, 2);
            EXPECT_NEAR(swapped.r, neutral.b, 2);

            // Two rooms with different tables.
            m_post_process.tone_mapping = {};
            m_color_table_blend         = {.table = table, .weight = 0.5f};
            const Image::Pixel between  = render_several(1).get(CENTER, CENTER);
            EXPECT_GT(between.r, neutral.b + 10);
            EXPECT_LT(between.r, neutral.r - 10);
            EXPECT_NEAR(between.r, between.b, 3);
            m_color_table_blend.weight = 1.0f;
            EXPECT_NEAR(render_several(1).get(CENTER, CENTER).b, neutral.r, 2);
        }

        TEST_F(ImageEffectsTest, LensEffectsChangeTheCorners) {
            add(m_cube,
                create_color({0.4f, 0.4f, 0.4f}, ShadingModel::Unlit),
                math::to_affine({.translation = {}, .scale = {20.0f, 20.0f, 0.1f}}));
            const Image plain       = render_several(1);
            m_post_process.vignette = 0.5f;
            const Image vignette    = render_several(1);
            EXPECT_LE(
                std::abs(get_brightness(plain.get(CENTER, CENTER)) - get_brightness(vignette.get(CENTER, CENTER))),
                3
            );
            EXPECT_LT(get_brightness(vignette.get(2, 2)), get_brightness(plain.get(2, 2)) - 40);

            m_post_process.vignette   = 0.0f;
            m_post_process.film_grain = 0.3f;
            const Image grain         = render_several(1);
            EXPECT_GT(get_difference(plain, grain), 2.0);
            EXPECT_NEAR(get_average(plain), get_average(grain), 1.0) << "Grain must not change the brightness";
            m_live_settings.film_grain = false;
            EXPECT_EQ(get_largest_difference(plain, render_several(1)), 0) << "The player switched it off";
        }

        /** @brief Return the number of pixels between dark and bright in a row. */
        [[nodiscard]] u32 get_edge_width(const Image& image, u32 first, u32 last) {
            u32 count = 0;
            for (u32 x = first; x < last; ++x) {
                const i32 value = get_brightness(image.get(x, CENTER));
                count += value > 60 && value < 560 ? 1 : 0;
            }

            return count;
        }

        TEST_F(ImageEffectsTest, FocusMovesBetweenNearAndFar) {
            const auto white = create_color({2.0f, 2.0f, 2.0f}, ShadingModel::Unlit);
            add(m_cube, white, math::to_affine({.translation = {-0.35f, 0.0f, 4.0f}, .scale = {0.3f, 0.3f, 0.01f}}));
            add(m_cube, white, math::to_affine({.translation = {7.0f, 0.0f, -15.0f}, .scale = {6.0f, 6.0f, 0.1f}}));
            const Image sharp                            = render_several(1);
            m_post_process.depth_of_field.enabled        = true;
            m_post_process.depth_of_field.f_stop         = 0.5f;
            m_post_process.depth_of_field.focus_distance = 1.0f;
            const Image near_focus                       = render_several(1);
            m_post_process.depth_of_field.focus_distance = 20.0f;
            const Image far_focus                        = render_several(1);
            sharp.save("focus_off");
            near_focus.save("focus_near");
            far_focus.save("focus_far");
            EXPECT_LE(get_edge_width(sharp, 0, SIZE), 1u);
            EXPECT_LE(get_edge_width(near_focus, 0, CENTER), 2u) << "The near object is sharp";
            EXPECT_GE(get_edge_width(near_focus, CENTER, SIZE), 3u) << "The far object is blurred";
            EXPECT_GE(get_edge_width(far_focus, 0, CENTER), 3u) << "The blur reaches over the background";
            EXPECT_LE(get_edge_width(far_focus, CENTER, SIZE), 2u);

            // Every step on the way between them changes the image only a little.
            Image previous = near_focus;
            for (f32 distance = 1.0f; distance < 20.0f; distance *= 1.1f) {
                m_post_process.depth_of_field.focus_distance = distance;
                const Image next                             = render_several(1);
                EXPECT_LT(get_difference(previous, next), 3.0) << distance;
                previous = next;
            }
        }

        TEST_F(ImageEffectsTest, MotionBlurDoesNotDependOnTheFrameRate) {
            const auto           white  = create_color({2.0f, 2.0f, 2.0f}, ShadingModel::Unlit);
            const InstanceHandle object = add(m_cube, white, {});
            const auto           move   = [&](f32 delta) {
                constexpr f32 SPEED = 48.0f; // Meters per second.
                for (u32 i = 0; i < 3; ++i) {
                    const f32 x = (static_cast<f32>(i) - 2.0f) * SPEED * delta;
                    static_cast<void>(m_scene->get_write_packet().get_writer().set_transform(
                        object,
                        make_translation({x, 0.0f, 0.0f})
                    ));
                    m_time.delta = delta;
                    if (i < 2) {
                        static_cast<void>(render(m_renderer));
                    }
                }

                return render(m_renderer);
            };
            const Image sharp                       = move(1.0f / 60.0f);
            m_post_process.motion_blur.shutter_time = 1.0f / 120.0f;
            m_post_process.motion_blur.max_radius   = 0.1f;
            const Image fast                        = move(1.0f / 60.0f);
            const Image slow                        = move(1.0f / 30.0f);
            fast.save("motion_blur_60");
            slow.save("motion_blur_30");
            EXPECT_LE(get_edge_width(sharp, 0, SIZE), 2u);
            EXPECT_GE(get_edge_width(fast, 0, CENTER), 4u);
            EXPECT_GE(get_edge_width(fast, CENTER, SIZE), 4u);
            EXPECT_LT(get_difference(fast, slow), 0.5);

            m_live_settings.motion_blur = false;
            EXPECT_EQ(get_largest_difference(move(1.0f / 60.0f), sharp), 0) << "The player switched it off";
            m_live_settings.motion_blur = true;
            m_is_cut                    = true;
            EXPECT_EQ(get_largest_difference(render(m_renderer), sharp), 0) << "A cut is not a motion";
            m_time.delta = 0.0f;
            EXPECT_EQ(get_largest_difference(render_several(1), sharp), 0) << "Paused";
        }

    } // namespace
} // namespace wmoge::render::test
