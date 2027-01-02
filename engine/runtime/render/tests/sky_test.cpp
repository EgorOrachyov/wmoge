// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/render/texture_data.hpp>

#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;
        constexpr f32 DEGREE = std::numbers::pi_v<f32> / 180.0f;

        /** @brief The camera stands two meters above a white floor and looks along -Z, from where the sun comes. */
        class SkyTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_cube     = create_mesh(make_cube());
                m_white    = create_material({}, {.base_color = {0.8f, 0.8f, 0.8f}, .roughness = 1.0f});
                look(0.0f);
                m_post_process.exposure.ev = 14.0f;
                m_environment.sky.mode     = SkyMode::Atmosphere;
            }

            void look(f32 pitch, f32 yaw = 0.0f) {
                m_camera.world_from_camera = math::to_affine({
                    .translation = {0.0f, 2.0f, 0.0f},
                    .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, yaw * DEGREE)
                                   * math::from_axis_angle({1.0f, 0.0f, 0.0f}, pitch * DEGREE),
                });
            }

            /** @brief Put the sun above the horizon by an angle in degrees. */
            void set_sun(f32 elevation, f32 intensity = 128'000.0f) {
                const f32 angle = elevation * DEGREE;
                m_scene->get_write_packet().set_sun({
                    .direction = {0.0f, -std::sin(angle), std::cos(angle)},
                    .intensity = intensity,
                });
                m_scene->get_write_packet().set_environment(m_environment);
            }

            void add_floor() {
                add(m_cube, m_white, math::to_affine({.translation = {0, -1, 0}, .scale = {500, 1, 500}}));
            }

            /** @brief Create a texture of four pixels. */
            [[nodiscard]] Handle<Texture>
            create_texture(const Image::Pixel (&pixels)[4], TextureUse use = TextureUse::Color) {
                TextureData data;
                data.desc = {.width = 2, .height = 2, .format = TextureFormat::Rgba8, .use = use};
                data.mips = std::as_bytes(Span<const Image::Pixel>(pixels));
                return m_system->create_texture(data).value();
            }

            /** @brief Return the average difference of two images. */
            [[nodiscard]] static f32 get_difference(const Image& a, const Image& b) {
                f32 sum = 0.0f;
                for (usize i = 0; i < a.pixels.size(); ++i) {
                    sum += static_cast<f32>(std::abs(a.pixels[i].g - b.pixels[i].g));
                }

                return sum / static_cast<f32>(a.pixels.size());
            }

            [[nodiscard]] Image render_several(u32 count = 4) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                }

                return image;
            }

            RendererHandle           m_renderer;
            Handle<Mesh>             m_cube;
            Handle<MaterialInstance> m_white;
            Environment              m_environment;
        };

        TEST_F(SkyTest, TheColorFollowsTheSun) {
            add_floor();
            look(10.0f);
            set_sun(50.0f);
            const Image noon = render_several();
            noon.save("sky_noon");
            EXPECT_GT(noon.get(CENTER, 10).b, noon.get(CENTER, 10).r + 30) << "Blue sky";
            EXPECT_NEAR(noon.get(CENTER, 120).r, noon.get(CENTER, 120).b, 15) << "White light";

            m_post_process.exposure.ev = 11.0f;
            set_sun(2.0f);
            const Image sunset = render_several();
            sunset.save("sky_sunset");
            EXPECT_GT(sunset.get(CENTER, 81).r, sunset.get(CENTER, 81).b + 30) << "Red horizon";
            EXPECT_GT(sunset.get(CENTER, 81).r, sunset.get(2, 10).r + 40);

            m_post_process.exposure.ev = 14.0f;
            set_sun(-12.0f);
            const Image night = render_several();
            EXPECT_LT(night.get(CENTER, 10).b, 5);
            EXPECT_LT(night.get(CENTER, 120).b, 5);
        }

        TEST_F(SkyTest, TheSunIsADisk) {
            look(15.0f);
            m_environment.sky.sun_size = 10.0f * DEGREE;
            m_post_process.exposure.ev = 22.0f;
            set_sun(15.0f);
            const Image sun = render_several();
            sun.save("sky_sun");
            EXPECT_GT(sun.get(CENTER, CENTER).r, 180);
            EXPECT_LT(sun.get(CENTER + 14, CENTER).r, 60);

            // The moon has an image. Its upper left corner is red, and a white one is below.
            const Image::Pixel red{255, 0, 0, 255};
            const Image::Pixel green{0, 255, 0, 255};
            m_environment.sky.sun_texture = create_texture({red, green, green, green});
            set_sun(15.0f);
            const Image moon = render_several();
            moon.save("sky_moon");
            EXPECT_GT(moon.get(CENTER - 4, CENTER - 4).r, moon.get(CENTER - 4, CENTER - 4).g);
            EXPECT_GT(moon.get(CENTER + 4, CENTER - 4).g, moon.get(CENTER + 4, CENTER - 4).r);
            EXPECT_GT(moon.get(CENTER - 4, CENTER + 4).g, moon.get(CENTER - 4, CENTER + 4).r);
        }

        TEST_F(SkyTest, StarsTurnAndAppearAtNight) {
            look(40.0f);
            const Image::Pixel red{255, 0, 0, 255};
            const Image::Pixel blue{0, 0, 255, 255};
            m_environment.sky.stars    = create_texture({red, blue, red, blue});
            m_post_process.exposure.ev = -6.0f;
            set_sun(-60.0f);
            const Image night = render_several();
            night.save("sky_stars");
            EXPECT_GT(night.get(20, CENTER).r, night.get(20, CENTER).b + 5) << "The left half of the image";
            EXPECT_GT(night.get(108, CENTER).b, night.get(108, CENTER).r + 5);

            m_environment.sky.star_rotation = math::from_axis_angle({0.0f, 1.0f, 0.0f}, 180.0f * DEGREE);
            set_sun(-60.0f);
            EXPECT_GT(render_several().get(20, CENTER).b, 50);
            m_post_process.exposure.ev = 14.0f;
            set_sun(50.0f);
            const Image day = render_several();
            EXPECT_NEAR(day.get(20, CENTER).b, day.get(108, CENTER).b, 3);
        }

        TEST_F(SkyTest, OtherSkiesHaveOneColorOrATexture) {
            const auto matte =
                create_material({}, {.base_color = {0.8f, 0.8f, 0.8f}, .roughness = 1.0f, .specular = 0.0f});
            add(m_cube, matte, math::to_affine({.translation = {0, -1, 0}, .scale = {500, 1, 500}}));
            look(10.0f);
            m_post_process.exposure.ev = 0.0f;
            m_environment.sky          = {.mode = SkyMode::Color, .color = {1.0f, 0.5f, 0.25f}, .intensity = 1.0f};
            set_sun(-10.0f, 0.0f);
            const Image color = render_several();
            EXPECT_EQ(color.get(5, 5).r, color.get(CENTER, 60).r);
            EXPECT_GT(color.get(5, 5).r, color.get(5, 5).b + 40);
            EXPECT_GT(color.get(CENTER, 120).r, color.get(CENTER, 120).b + 40) << "It lights the floor";

            const Image::Pixel red{255, 0, 0, 255};
            const Image::Pixel blue{0, 0, 255, 255};
            m_environment.sky.mode    = SkyMode::Texture;
            m_environment.sky.color   = {1.0f, 1.0f, 1.0f};
            m_environment.sky.texture = create_texture({red, blue, red, blue}, TextureUse::Color);
            set_sun(-10.0f, 0.0f);
            const Image texture = render_several();
            EXPECT_GT(texture.get(10, 20).r, texture.get(10, 20).b + 20);
            EXPECT_GT(texture.get(118, 20).b, texture.get(118, 20).r + 20);
            EXPECT_LT(texture.get(CENTER, 120).r, 3) << "Only the ambient color lights the floor";
        }

        TEST_F(SkyTest, UndersidesAreDarker) {
            // Two plates of the same material, one seen from below and one from above.
            add(m_cube, m_white, math::to_affine({.translation = {0, 3.5f, -5}, .scale = {3, 0.1f, 2}}));
            add(m_cube, m_white, math::to_affine({.translation = {0, 0.5f, -5}, .scale = {3, 0.1f, 2}}));
            m_post_process.exposure.ev = 0.0f;
            m_environment.sky          = {.mode = SkyMode::Color, .intensity = 1.0f};
            set_sun(-10.0f, 0.0f);
            const Image image = render_several();
            image.save("sky_undersides");
            EXPECT_GT(image.get(CENTER, 100).g, image.get(CENTER, 28).g + 40);

            // Even light comes from all directions.
            m_environment.sky               = {};
            m_environment.ambient_intensity = 1.0f;
            set_sun(-10.0f, 0.0f);
            const Image even = render_several();
            EXPECT_NEAR(even.get(CENTER, 100).g, even.get(CENTER, 28).g, 2);
        }

        TEST_F(SkyTest, SmoothSurfacesMirrorTheSky) {
            const auto mirror = create_material({}, {.base_color = {1, 1, 1}, .roughness = 0.0f, .metallic = 1.0f});
            add(m_cube, mirror, math::to_affine({.translation = {0, -1, 0}, .scale = {500, 1, 500}}));
            m_post_process.reflections.screen_space = false;
            look(0.0f);
            set_sun(40.0f);
            const Image noon = render_several();
            noon.save("sky_mirror");
            for (const u32 offset : {20u, 40u, 60u}) {
                const Image::Pixel above = noon.get(20, CENTER - 1 - offset);
                const Image::Pixel below = noon.get(20, CENTER + offset);
                EXPECT_NEAR(above.g, below.g, 12) << offset;
                EXPECT_NEAR(above.b, below.b, 12) << offset;
            }

            EXPECT_GT(noon.get(20, 70).g, noon.get(20, 120).g + 10) << "The sky is brighter at the horizon";

            // The image follows the sun within a few frames.
            m_post_process.exposure.ev = 11.0f;
            set_sun(2.0f);
            const Image evening = render_several(7);
            evening.save("sky_mirror_evening");
            EXPECT_GT(evening.get(20, 72).r, evening.get(20, 72).b + 20);
            m_is_cut         = true;
            const Image same = render_several(1);
            EXPECT_LT(get_difference(evening, same), 0.5f) << "The update was complete";
        }

        TEST_F(SkyTest, TheMirroredSkyHasClouds) {
            const auto mirror = create_material({}, {.base_color = {1, 1, 1}, .roughness = 0.0f, .metallic = 1.0f});
            add(m_cube, mirror, math::to_affine({.translation = {0, -1, 0}, .scale = {500, 1, 500}}));
            m_post_process.reflections.screen_space = false;
            look(-35.0f);
            set_sun(50.0f);
            const Image clear             = render_several();
            m_environment.clouds.coverage = 1.0f;
            set_sun(50.0f);
            const Image covered = render_several(7);
            covered.save("sky_mirror_clouds");
            EXPECT_GT(clear.get(20, 80).b, clear.get(20, 80).r + 20);
            EXPECT_LT(covered.get(20, 80).b, covered.get(20, 80).r + 5);
        }

        TEST_F(SkyTest, HazeHidesDistantObjects) {
            const auto black = create_material({}, {.base_color = {0, 0, 0}, .roughness = 1.0f, .specular = 0.0f});
            add(m_cube, black, math::to_affine({.translation = {-10, 0, -20}, .scale = {9, 20, 1}}));
            add(m_cube, black, math::to_affine({.translation = {10'000, 0, -20'000}, .scale = {9'900, 20'000, 1}}));
            set_sun(40.0f);
            const Image image = render_several();
            image.save("sky_haze");
            EXPECT_LT(image.get(32, CENTER).b, 8);
            EXPECT_GT(image.get(96, CENTER).b, 50);
            EXPECT_GT(image.get(96, CENTER).b, image.get(96, CENTER).r);
        }

        TEST_F(SkyTest, CloudsFollowTheCoverage) {
            look(60.0f);
            set_sun(50.0f);
            const Image clear = render_several(8);
            f32         last  = -1.0f;
            for (const f32 coverage : {0.25f, 0.5f, 0.75f, 1.0f}) {
                m_environment.clouds.coverage = coverage;
                set_sun(50.0f);
                m_is_cut          = true;
                const Image image = render_several(8);
                image.save(("sky_clouds_" + std::to_string(static_cast<u32>(coverage * 100.0f))).c_str());
                u32 covered = 0;
                for (usize i = 0; i < image.pixels.size(); ++i) {
                    covered += std::abs(image.pixels[i].r - clear.pixels[i].r) > 12 ? 1u : 0u;
                }

                const f32 part = static_cast<f32>(covered) / static_cast<f32>(image.pixels.size());
                EXPECT_GT(part, last) << coverage;
                EXPECT_NEAR(part, coverage, 0.3f);
                last = part;
            }

            EXPECT_GT(last, 0.98f) << "No hole in a closed layer";
        }

        TEST_F(SkyTest, CloudsThrowShadows) {
            // Look down from a high place. The dark spots move with the wind.
            add_floor();
            m_camera.world_from_camera = math::to_affine({
                .translation = {0.0f, 900.0f, 0.0f},
                .rotation    = math::from_axis_angle({1.0f, 0.0f, 0.0f}, -90.0f * DEGREE),
            });
            m_camera.vertical_fov      = 90.0f * DEGREE;
            add(m_cube, m_white, math::to_affine({.translation = {0, -1, 0}, .scale = {5'000, 1, 5'000}}));
            m_environment.clouds.coverage = 0.5f;
            m_environment.clouds.density  = 0.1f;
            set_sun(70.0f);
            const Image first = render_several();
            first.save("sky_shadow");
            u32 dark = 0;
            for (const Image::Pixel& pixel : first.pixels) {
                dark += pixel.g < 130 ? 1u : 0u;
            }

            EXPECT_GT(dark, 1'000u);
            EXPECT_LT(dark, 15'000u);

            m_environment.wind = {.direction = {1.0f, 0.0f, 0.0f}, .speed = 1'000.0f};
            set_sun(70.0f);
            const Image second = render_several(7);
            second.save("sky_shadow_moved");
            static_cast<void>(second);
            EXPECT_GT(get_difference(first, second), 5.0f);
        }

        TEST_F(SkyTest, CloudsAreStableWhileTheCameraTurns) {
            m_live_settings.anti_aliasing = AntiAliasing::Taa;
            m_environment.clouds.coverage = 0.5f;
            set_sun(45.0f);
            Image moving;
            for (u32 i = 0; i <= 12; ++i) {
                look(35.0f, 10.0f * static_cast<f32>(i));
                moving = render(m_renderer);
            }

            moving.save("sky_turning");
            const Image still = render_several(40);
            still.save("sky_still");
            EXPECT_LT(get_difference(moving, still), 4.0f);

            // Nothing remains of the clouds after the sky was hidden for some time.
            look(-60.0f);
            add_floor();
            static_cast<void>(render_several(3));
            look(35.0f, 120.0f);
            EXPECT_LT(get_difference(render_several(3), still), 4.0f);
        }

        TEST_F(SkyTest, CloudsDarkenFog) {
            // Only the sun lights the fog in front of a black wall.
            add(m_cube,
                create_material({}, {.base_color = {0, 0, 0}, .roughness = 1.0f, .specular = 0.0f}),
                math::to_affine({.translation = {0, 0, -40}, .scale = {200, 10, 1}}));
            m_environment.sky        = {.mode = SkyMode::Color, .intensity = 0.0f};
            m_environment.height_fog = {.density = 0.01f, .base_height = 1'000.0f};
            m_environment.clouds     = {.coverage = 0.0f, .density = 0.2f, .thickness = 3'000.0f};
            set_sun(60.0f);
            const Image clear             = render_several(8);
            m_environment.clouds.coverage = 1.0f;
            set_sun(60.0f);
            m_is_cut            = true;
            const Image covered = render_several(8);
            EXPECT_GT(clear.get(CENTER, CENTER).g, 60);
            EXPECT_LT(covered.get(CENTER, CENTER).g, clear.get(CENTER, CENTER).g / 2);
        }

        TEST_F(SkyTest, ClosedRoomsDrawNoSky) {
            // A black wall covers the left half, later all of the view.
            m_environment.clouds.coverage = 1.0f;
            m_post_process.exposure.ev    = 12.0f;
            set_sun(50.0f);
            const auto black = create_material({}, {.base_color = {0, 0, 0}, .roughness = 1.0f, .specular = 0.0f});
            add(m_cube, black, math::to_affine({.translation = {-10, 0, -5}, .scale = {10, 50, 0.1f}}));
            const Image half = render_several();
            EXPECT_LT(half.get(30, 40).b, 10);
            EXPECT_GT(half.get(90, 40).b, 60);
            add(m_cube, black, math::to_affine({.translation = {10, 0, -5}, .scale = {10, 50, 0.1f}}));
            const Image room = render_several();
            EXPECT_LT(room.get(90, 40).b, 10);
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(SkyTest, TheDebugViewShowsCloudsAndTiles) {
            add_floor();
            m_environment.clouds.coverage = 1.0f;
            set_sun(45.0f);
            m_system->get_debug_view().view = DebugView::Clouds;
            const Image image               = render_several();
            image.save("sky_debug");
            EXPECT_GT(image.get(CENTER, 20).b, 150) << "Clouds";
            EXPECT_GT(image.get(CENTER, 110).r, image.get(CENTER, 110).b + 40) << "No sky";

            m_environment.clouds.coverage   = 0.0f;
            m_system->get_debug_view().view = DebugView::ReflectedSky;
            set_sun(45.0f);
            const Image sky = render_several(7);
            sky.save("sky_debug_cubemap");
            EXPECT_GT(sky.get(CENTER, 4).b, sky.get(CENTER, 4).r + 20) << "The blue sky above";
            EXPECT_NEAR(sky.get(CENTER, 22).b, sky.get(CENTER, 22).r, 25) << "The gray ground below";
        }
#endif

    } // namespace
} // namespace wmoge::render::test
