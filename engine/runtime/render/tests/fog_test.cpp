// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/math/transform.hpp>
#include <wmoge/render/effects.generated.hpp>

#include <cmath>
#include <cstdlib>

namespace wmoge::render::test {
    namespace {

        constexpr u32   CENTER = 64;
        constexpr Color WHITE  = {1.0f, 1.0f, 1.0f};
        constexpr Color BLACK  = {0.0f, 0.0f, 0.0f};

        /** @brief The camera looks along -Z at a wall that is ten meters away. */
        class FogTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_cube     = create_mesh(make_cube());
                m_black    = create_material({}, {.base_color = BLACK, .roughness = 1.0f, .specular = 0.0f});
                m_camera.world_from_camera = make_translation({});
            }

            [[nodiscard]] RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc         = ImageTest::get_system_desc();
                desc.settings.max_fog_volumes = 100;
                return desc;
            }

            [[nodiscard]] PacketWriter& get_writer() { return m_scene->get_write_packet().get_writer(); }

            [[nodiscard]] static Affine3 make_box(const Vec3& center, const Vec3& size) {
                return math::to_affine({.translation = center, .scale = size});
            }

            [[nodiscard]] Handle<MaterialInstance> create_glow(const Color& luminance) {
                return create_material({.shading = ShadingModel::Unlit}, {.base_color = luminance});
            }

            /** @brief Add a box that is two meters thick and hides everything behind its front. */
            InstanceHandle add_wall(f32 distance, Handle<MaterialInstance> material) {
                return add(
                    m_cube,
                    material,
                    make_box({0.0f, 0.0f, -distance - 1.0f}, {distance * 4.0f, distance * 4.0f, 1.0f})
                );
            }

            void set_fog(const HeightFog& fog, f32 ambient = 0.0f) {
                m_scene->get_write_packet().set_environment({.ambient_intensity = ambient, .height_fog = fog});
            }

            [[nodiscard]] Image render_several(u32 count = 4) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                }

                return image;
            }

            /** @brief Render without light and fog of earlier images. */
            [[nodiscard]] Image render_new(u32 count = 30) {
                m_is_cut = true;
                return render_several(count);
            }

            /** @brief Show a luminance without fog. */
            [[nodiscard]] Image::Pixel get_expected(f32 luminance) {
                const InstanceHandle wall   = add_wall(0.5f, create_glow({luminance, luminance, luminance}));
                const Image::Pixel   result = render_several(3).get(CENTER, CENTER);
                static_cast<void>(get_writer().remove_instance(wall));
                return result;
            }

            static void expect_near(const Image::Pixel& pixel, const Image::Pixel& expected, i32 tolerance = 4) {
                EXPECT_NEAR(pixel.r, expected.r, tolerance);
                EXPECT_NEAR(pixel.g, expected.g, tolerance);
                EXPECT_NEAR(pixel.b, expected.b, tolerance);
            }

            RendererHandle           m_renderer;
            Handle<Mesh>             m_cube;
            Handle<MaterialInstance> m_black;
        };

        TEST_F(FogTest, TheAirHidesDistantSurfaces) {
            add_wall(10.0f, create_glow(WHITE));
            const Image clear = render_several();
            set_fog({.density = 0.1f, .albedo = BLACK});
            const Image fog = render_several();
            fog.save("fog_black");
            expect_near(fog.get(CENTER, CENTER), get_expected(std::exp(-1.0f)));

            // The way to the corners is longer.
            EXPECT_LT(fog.get(2, 125).r, fog.get(CENTER, CENTER).r);

            set_fog({});
            expect_near(render_several().get(CENTER, CENTER), clear.get(CENTER, CENTER), 1);
        }

        TEST_F(FogTest, LightFromEverywhereFillsTheAir) {
            add_wall(10.0f, m_black);
            set_fog({.density = 0.1f}, 0.5f);
            const Image fog = render_several();
            fog.save("fog_ambient");
            expect_near(fog.get(CENTER, CENTER), get_expected(0.5f * (1.0f - std::exp(-1.0f))));
        }

        TEST_F(FogTest, TheGridContinuesInTheDistance) {
            const Handle<MaterialInstance> material = create_glow(WHITE);
            for (const f32 distance : {60.0f, 63.5f, 66.0f, 120.0f}) {
                const InstanceHandle wall = add_wall(distance, material);
                set_fog({.density = 0.02f, .max_distance = 100.0f}, 0.2f);
                const Image::Pixel pixel = render_several().get(CENTER, CENTER);
                static_cast<void>(get_writer().remove_instance(wall));
                set_fog({});
                const f32 passing = std::exp(-0.02f * std::min(distance, 100.0f));
                expect_near(pixel, get_expected(passing + 0.2f * (1.0f - passing)), 3);
            }
        }

        TEST_F(FogTest, FogGetsThinnerWithTheHeight) {
            add_wall(10.0f, create_glow(WHITE));
            m_camera.world_from_camera = make_translation({0.0f, 4.0f, 0.0f});
            set_fog({.density = 0.2f, .base_height = 1.0f, .falloff = 3.0f, .albedo = BLACK});
            const Image fog = render_several();
            fog.save("fog_height");
            expect_near(fog.get(CENTER, CENTER), get_expected(std::exp(-2.0f * std::exp(-1.0f))));
            EXPECT_GT(fog.get(CENTER, 4).r, fog.get(CENTER, CENTER).r + 10);
            EXPECT_LT(fog.get(CENTER, 124).r, fog.get(CENTER, CENTER).r - 10);
        }

        TEST_F(FogTest, VolumesAddAndRemoveFog) {
            add_wall(10.0f, create_glow(WHITE));
            const Image clear = render_new();

            // Dense fog on the left side only.
            FogVolumeDesc dense{
                .transform    = make_box({-10.0f, 0.0f, -6.0f}, {20.0f, 20.0f, 4.0f}),
                .density      = 0.5f,
                .edge_falloff = 0.1f,
                .albedo       = BLACK,
            };
            const FogVolumeHandle volume = get_writer().add_fog_volume(dense).value();
            Image                 image  = render_new();
            image.save("fog_volume");
            expect_near(image.get(112, CENTER), clear.get(112, CENTER), 1);
            expect_near(image.get(48, CENTER), get_expected(std::exp(-2.0f)), 12);

            // A volume without fog takes away what larger ones and the height fog contain.
            set_fog({.density = 0.1f, .albedo = BLACK});
            const FogVolumeHandle room = get_writer()
                                             .add_fog_volume({
                                                 .blend        = FogBlend::Remove,
                                                 .transform    = make_box({0.0f, 0.0f, -5.0f}, {30.0f, 18.0f, 12.0f}),
                                                 .edge_falloff = 0.1f,
                                             })
                                             .value();
            image                      = render_new();
            image.save("fog_removed");
            expect_near(image.get(112, CENTER), clear.get(112, CENTER), 2);
            expect_near(image.get(48, CENTER), get_expected(std::exp(-2.0f)), 6); // Smaller than the room, so it stays.

            dense.transform = make_box({-20.0f, 0.0f, -6.0f}, {40.0f, 40.0f, 4.0f});
            ASSERT_TRUE(get_writer().set_fog_volume(volume, dense));
            image = render_new();
            expect_near(image.get(48, CENTER), clear.get(48, CENTER), 2);

            ASSERT_TRUE(get_writer().remove_fog_volume(room));
            ASSERT_TRUE(get_writer().remove_fog_volume(volume));
            set_fog({});
            image = render_new();
            expect_near(image.get(48, CENTER), clear.get(48, CENTER), 0);
            EXPECT_EQ(m_scene->get_stats().fog_volume_count, 0u);
        }

        TEST_F(FogTest, GlowingSpheresHaveSoftBorders) {
            add_wall(10.0f, m_black);
            FogVolumeDesc desc{
                .shape        = FogShape::Sphere,
                .transform    = make_box({0.0f, 0.0f, -6.0f}, {4.0f, 4.0f, 4.0f}),
                .density      = 0.001f,
                .edge_falloff = 1.0f,
                .emission     = {0.2f, 0.2f, 0.2f},
            };
            const FogVolumeHandle volume = get_writer().add_fog_volume(desc).value();
            const Image           even   = render_several();
            even.save("fog_sphere");
            EXPECT_GT(even.get(CENTER, CENTER).r, even.get(CENTER - 18, CENTER).r);
            EXPECT_GT(even.get(CENTER - 18, CENTER).r, 20);
            EXPECT_LT(even.get(4, 4).r, 2);

            desc.noise_amount = 1.0f;
            desc.noise_scale  = 0.5f;
            ASSERT_TRUE(get_writer().set_fog_volume(volume, desc));
            const Image noise = render_new();
            noise.save("fog_noise");
            u32 difference = 0;
            for (u32 x = 48; x < 80; ++x) {
                difference += static_cast<u32>(std::abs(noise.get(x, CENTER).r - even.get(x, CENTER).r));
            }

            EXPECT_GT(difference, 32u * 3);
        }

        TEST_F(FogTest, ObjectsInterruptTheBeamOfALight) {
            add_wall(10.0f, m_black);
            set_fog({.density = 0.02f});
            LightDesc lamp{
                .type        = LightType::Spot,
                .position    = {-3.0f, 0.0f, -6.0f},
                .direction   = {1.0f, 0.0f, 0.0f},
                .intensity   = 30'000.0f,
                .range       = 20.0f,
                .inner_angle = 0.1f,
                .outer_angle = 0.15f,
                .flags       = LightFlag::CastShadow,
            };
            const LightHandle light = get_writer().add_light(lamp).value();
            const Image       beam  = render_new();
            beam.save("fog_beam");
            EXPECT_GT(beam.get(CENTER - 10, CENTER).r, 60);
            EXPECT_GT(beam.get(CENTER + 24, CENTER).r, 20);
            EXPECT_LT(beam.get(CENTER + 10, CENTER - 40).r, 10);

            add(m_cube, m_black, make_box({0.0f, 0.0f, -6.0f}, {0.1f, 1.0f, 1.0f}));
            const Image shadow = render_new();
            shadow.save("fog_beam_shadow");
            EXPECT_GT(shadow.get(CENTER - 10, CENTER).r, 60);
            EXPECT_LT(shadow.get(CENTER + 24, CENTER).r, beam.get(CENTER + 24, CENTER).r / 3);

            lamp.fog_intensity = 0.0f;
            ASSERT_TRUE(get_writer().set_light(light, lamp));
            EXPECT_LT(render_new().get(CENTER - 10, CENTER).r, 5);
        }

        TEST_F(FogTest, FastLightsLeaveNoTrail) {
            add_wall(10.0f, m_black);
            set_fog({.density = 0.02f});
            LightDesc lamp{
                .type        = LightType::Spot,
                .position    = {-4.0f, 1.5f, -6.0f},
                .direction   = {1.0f, 0.0f, 0.0f},
                .intensity   = 20'000.0f,
                .range       = 20.0f,
                .inner_angle = 0.1f,
                .outer_angle = 0.15f,
            };
            const LightHandle light = get_writer().add_light(lamp).value();
            const auto        jump  = [&](f32 height) {
                lamp.position.y = height;
                static_cast<void>(get_writer().set_light(light, lamp));
            };
            const u32 old_row = 35;
            EXPECT_GT(render_new().get(CENTER, old_row).r, 30);
            jump(-1.5f);
            EXPECT_GT(render_several(2).get(CENTER, old_row).r, 15); // The history still contains it.

            lamp.flags = LightFlag::FastInFog;
            jump(1.5f);
            const Image fast = render_new();
            fast.save("fog_fast");
            EXPECT_GT(fast.get(CENTER, old_row).r, 30);
            jump(-1.5f);
            EXPECT_LT(render_several(2).get(CENTER, old_row).r, 5);
        }

        TEST_F(FogTest, TransparentObjectsAreInTheSameFog) {
            // Opaque on the left, transparent on the right, both in front of a wall that no light leaves.
            add_wall(10.0f, m_black);
            const Color color = {0.5f, 0.5f, 0.5f};
            const auto  glass = create_material(
                {.blend = BlendMode::Transparent, .shading = ShadingModel::Unlit},
                {.base_color = color}
            );
            add(m_cube, create_glow(color), make_box({-1.1f, 0.0f, -6.0f}, {1.0f, 1.0f, 1.0f}));
            add(m_cube, glass, make_box({1.1f, 0.0f, -6.0f}, {1.0f, 1.0f, 1.0f}));
            set_fog({.density = 0.15f}, 0.3f);
            const Image image = render_several();
            image.save("fog_transparent");
            expect_near(image.get(CENTER + 16, CENTER), image.get(CENTER - 16, CENTER), 2);

            // Light of additive objects gets weaker, but the fog is not added twice.
            const Image::Pixel background = image.get(CENTER, 8);
            const auto         invisible =
                create_material({.blend = BlendMode::Additive, .shading = ShadingModel::Unlit}, {.base_color = BLACK});
            add(m_cube, invisible, make_box({0.0f, 4.0f, -6.0f}, {1.0f, 1.0f, 1.0f}));
            expect_near(render_several().get(CENTER, 8), background, 1);
        }

        TEST_F(FogTest, ACameraMotionDoesNotShake) {
            add_wall(20.0f, m_black);
            set_fog({.density = 0.03f});
            ASSERT_TRUE(
                get_writer().add_light({
                    .position  = {0.0f, 0.0f, -10.0f},
                    .intensity = 50'000.0f,
                    .range     = 20.0f,
                })
            );
            static_cast<void>(render_several(40));
            Image old = render(m_renderer);
            for (u32 i = 1; i < 12; ++i) {
                m_camera.world_from_camera = make_translation({static_cast<f32>(i) * 0.01f, 0.0f, 0.0f});
                const Image image          = render(m_renderer);
                i32         largest        = 0;
                for (u32 k = 0; k < image.pixels.size(); ++k) {
                    largest = std::max(largest, std::abs(image.pixels[k].r - old.pixels[k].r));
                }

                EXPECT_LE(largest, 10) << i;
                old = image;
            }

            old.save("fog_moving");
        }

        TEST_F(FogTest, FogDimsFlares) {
            const FlareElement elements[] = {{.texture = {}, .position = 0.0f, .size = 0.3f}};
            const auto         lens       = m_system->create_lens_flare(elements).value();
            add_wall(10.0f, m_black);
            ASSERT_TRUE(
                get_writer().add_flare({
                    .flare     = lens,
                    .position  = {0.0f, 0.0f, -6.0f},
                    .direction = {0.0f, 0.0f, 1.0f},
                })
            );
            const i32 clear = render_new().get(CENTER, CENTER).r;
            set_fog({.density = 0.3f, .albedo = BLACK});
            const i32 dimmed = render_new().get(CENTER, CENTER).r;
            EXPECT_LT(dimmed, clear * 2 / 3);
            EXPECT_GT(dimmed, 10);
        }

        TEST_F(FogTest, OnlyTheLargestVolumesApply) {
            add_wall(10.0f, create_glow(WHITE));
            std::vector<FogVolumeHandle> volumes;
            for (u32 i = 0; i < 64; ++i) {
                const FogVolumeDesc desc{.transform = make_box({0.0f, 0.0f, -5.0f}, {4.0f, 4.0f, 4.0f})};
                volumes.push_back(get_writer().add_fog_volume(desc).value());
            }

            const Image clear = render_several();
            m_sink.count      = 0;
            ASSERT_TRUE(
                get_writer().add_fog_volume({
                    .transform = make_box({0.0f, 0.0f, -5.0f}, {2.0f, 2.0f, 2.0f}),
                    .density   = 5.0f,
                    .albedo    = BLACK,
                })
            );
            expect_near(render_several().get(CENTER, CENTER), clear.get(CENTER, CENTER), 0);
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);

            ASSERT_TRUE(get_writer().remove_fog_volume(volumes[0]));
            EXPECT_LT(render_new().get(CENTER, CENTER).r, 20);
            m_sink.count = 0;
        }

        TEST_F(FogTest, ASceneHasALimitedNumberOfVolumes) {
            for (u32 i = 0; i < 100; ++i) {
                ASSERT_TRUE(get_writer().add_fog_volume({}));
            }

            EXPECT_FALSE(get_writer().add_fog_volume({}));
            log::flush();
            m_sink.count = 0;
        }

    } // namespace
} // namespace wmoge::render::test
