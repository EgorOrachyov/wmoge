// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/math/transform.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;
        constexpr f32 PI     = std::numbers::pi_v<f32>;

        [[nodiscard]] i32 get_brightness(const Image::Pixel& pixel) {
            return pixel.r + pixel.g + pixel.b;
        }

        /** @brief Average value of all channels. */
        [[nodiscard]] f64 get_average(const Image& image) {
            f64 sum = 0.0;
            for (const Image::Pixel& pixel : image.pixels) {
                sum += get_brightness(pixel);
            }

            return sum / static_cast<f64>(image.pixels.size() * 3);
        }

        /** @brief A wall at z = 0, seen from a distance of five meters, and a floor at y = -1.5. */
        class EffectsTest : public ImageTest {
        protected:
            static constexpr InstanceFlags RECEIVER =
                InstanceFlag::Visible | InstanceFlag::CastShadow | InstanceFlag::ReceiveDecals;

            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_cube     = create_mesh(make_cube());
                m_gray     = create_material({}, {.base_color = {0.4f, 0.4f, 0.4f}, .roughness = 1.0f});
                m_wall     = add_box({0.0f, 0.0f, -0.5f}, {8.0f, 8.0f, 0.5f}, RECEIVER);
                m_scene->get_write_packet().set_environment({.ambient_intensity = 1.0f});
            }

            [[nodiscard]] RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc            = ImageTest::get_system_desc();
                desc.settings.shadow_atlas_size  = 1024;
                desc.settings.max_decals         = 1024;
                desc.settings.max_visible_decals = 1000;
                return desc;
            }

            [[nodiscard]] static Affine3 make_box(const Vec3& center, const Vec3& size) {
                return math::to_affine({.translation = center, .scale = size});
            }

            InstanceHandle add_box(const Vec3& center, const Vec3& half_size, InstanceFlags flags) {
                const Handle<MaterialInstance> materials[] = {m_gray};
                return get_writer()
                    .add_instance({
                        .mesh      = m_cube,
                        .materials = materials,
                        .transform = make_box(center, half_size),
                        .flags     = flags,
                    })
                    .value();
            }

            [[nodiscard]] PacketWriter& get_writer() { return m_scene->get_write_packet().get_writer(); }

            [[nodiscard]] static schema::Optional<Color> make_tint(f32 r, f32 g, f32 b, f32 a = 1.0f) {
                return {.value = {r, g, b, a}, .present = 1};
            }

            [[nodiscard]] Handle<Decal> create_decal(const schema::Optional<Color>& tint) {
                DecalDesc desc;
                desc.tint = tint;
                return m_system->create_decal(desc).value();
            }

            DecalHandle add_decal(const DecalInstanceDesc& desc) { return get_writer().add_decal(desc).value(); }

            /** @brief Create a texture of four pixels. */
            [[nodiscard]] schema::AssetRef<Texture>
            create_texture(const Image::Pixel (&pixels)[4], TextureUse use = TextureUse::Mask) {
                TextureData data;
                data.desc = {.width = 2, .height = 2, .format = TextureFormat::Rgba8, .use = use};
                data.mips = std::as_bytes(Span<const Image::Pixel>(pixels));
                return schema::AssetRef<Texture>(m_system->create_texture(data).value());
            }

            /** @brief Render until all new textures are ready. */
            [[nodiscard]] Image render_several(u32 count = 3) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                    m_time.seconds += m_time.delta;
                }

                return image;
            }

            /** @brief Return the pixel that shows a point of the wall. */
            [[nodiscard]] Image::Pixel get_at(const Image& image, f32 x, f32 y) const {
                const Vec3 camera = m_camera.world_from_camera.get_translation();
                const f32  scale  = 0.5f * SIZE / (std::tan(m_camera.vertical_fov * 0.5f) * camera.z);
                const auto place  = [&](f32 value) { return static_cast<u32>(std::clamp(value, 0.0f, SIZE - 1.0f)); };
                return image.get(
                    place(0.5f * SIZE + (x - camera.x) * scale),
                    place(0.5f * SIZE - (y - camera.y) * scale)
                );
            }

            RendererHandle           m_renderer;
            Handle<Mesh>             m_cube;
            Handle<MaterialInstance> m_gray;
            InstanceHandle           m_wall;
        };

        TEST_F(EffectsTest, DecalsCoverEachOtherByPriority) {
            const Image         plain = render_several();
            const Handle<Decal> red   = create_decal(make_tint(0.8f, 0.0f, 0.0f));
            const Handle<Decal> blue  = create_decal(make_tint(0.0f, 0.0f, 0.8f));
            const DecalHandle   first = add_decal(
                {.decal = red, .transform = make_box({-0.3f, 0.0f, 0.0f}, {1.2f, 1.2f, 0.4f}), .priority = 1}
            );
            add_decal({.decal = blue, .transform = make_box({0.3f, 0.0f, 0.0f}, {1.2f, 1.2f, 0.4f})});
            const Image image = render_several();
            image.save("decals_priority");
            EXPECT_GT(get_at(image, -0.6f, 0.0f).r, get_at(image, -0.6f, 0.0f).b + 50);
            EXPECT_GT(get_at(image, 0.1f, 0.0f).r, get_at(image, 0.1f, 0.0f).b + 50) << "Red has the higher priority";
            EXPECT_GT(get_at(image, 0.7f, 0.0f).b, get_at(image, 0.7f, 0.0f).r + 50);
            EXPECT_EQ(get_brightness(get_at(image, 0.0f, 0.8f)), get_brightness(get_at(plain, 0.0f, 0.8f)))
                << "Nothing changes outside the boxes";

            // Lower priority, then half transparent, then gone.
            ASSERT_TRUE(
                get_writer().set_decal(
                    first,
                    {.decal     = red,
                     .transform = make_box({-0.3f, 0.0f, 0.0f}, {1.2f, 1.2f, 0.4f}),
                     .opacity   = 0.5f,
                     .priority  = -1}
                )
            );
            const Image below = render_several();
            EXPECT_GT(get_at(below, 0.1f, 0.0f).b, get_at(below, 0.1f, 0.0f).r + 50);
            EXPECT_LT(get_at(below, -0.6f, 0.0f).r, get_at(image, -0.6f, 0.0f).r);
            EXPECT_GT(get_at(below, -0.6f, 0.0f).g, 20) << "The wall shines through";
            ASSERT_TRUE(get_writer().remove_decal(first));
            EXPECT_EQ(
                get_brightness(get_at(render_several(), -0.6f, 0.0f)),
                get_brightness(get_at(plain, -0.6f, 0.0f))
            );
        }

        TEST_F(EffectsTest, DecalsShowTheirTextures) {
            // Opaque at the top left and the bottom right.
            DecalDesc desc;
            desc.color = create_texture({{255, 0, 0, 255}, {0, 255, 0, 0}, {0, 255, 0, 0}, {0, 0, 255, 255}});

            // Turns the surface to the right.
            constexpr Image::Pixel RIGHT = {230, 128, 255, 255};
            desc.normal                  = create_texture({RIGHT, RIGHT, RIGHT, RIGHT}, TextureUse::Normal);
            const Handle<Decal> image    = m_system->create_decal(desc).value();
            add_decal({.decal = image, .transform = make_box({0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.4f})});
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.05f});
            m_scene->get_write_packet().set_sun({
                .direction    = math::normalize(Vec3(-1.0f, 0.0f, -0.2f)),
                .intensity    = 8.0f,
                .casts_shadow = false,
            });
            const Image right = render_several(4);
            right.save("decals_textures");
            EXPECT_GT(get_at(right, -0.7f, 0.7f).r, 100);
            EXPECT_GT(get_at(right, -0.7f, 0.7f).r, get_at(right, -0.7f, 0.7f).b + 80);
            EXPECT_GT(get_at(right, 0.7f, -0.7f).b, 100);
            EXPECT_NEAR(get_at(right, 0.7f, 0.7f).r, get_at(right, 0.7f, 0.7f).g, 3) << "Transparent";

            m_scene->get_write_packet().set_sun({
                .direction    = math::normalize(Vec3(1.0f, 0.0f, -0.2f)),
                .intensity    = 8.0f,
                .casts_shadow = false,
            });
            const Image left = render_several();
            EXPECT_LT(get_at(left, -0.7f, 0.7f).r, get_at(right, -0.7f, 0.7f).r / 2) << "The surface faces away";
            EXPECT_NEAR(get_at(left, 1.3f, 0.0f).r, get_at(right, 1.3f, 0.0f).r, 2);
        }

        TEST_F(EffectsTest, DecalsStayOnTheirSurfaces) {
            add_box({0.0f, -2.0f, 2.0f}, {8.0f, 0.5f, 2.0f}, RECEIVER);
            const InstanceHandle character =
                add_box({0.0f, -1.2f, 1.0f}, {0.3f, 0.3f, 0.3f}, InstanceFlag::Visible | InstanceFlag::CastShadow);
            const Handle<Decal> red = create_decal(make_tint(0.9f, 0.0f, 0.0f));

            // Points up, and its box also contains the character and a part of the wall.
            const Affine3 down = math::to_affine({
                .translation = {0.0f, -1.5f, 1.0f},
                .rotation    = math::from_axis_angle({1.0f, 0.0f, 0.0f}, -0.5f * PI),
                .scale       = {2.4f, 2.4f, 2.0f},
            });
            add_decal({.decal = red, .transform = down});
            const Image image = render_several();
            image.save("decals_floor");
            const auto is_red = [](const Image::Pixel& pixel) { return pixel.r > pixel.g + 50; };
            EXPECT_TRUE(is_red(image.get(CENTER - 25, 112))) << "Floor";
            EXPECT_FALSE(is_red(image.get(CENTER, 103))) << "The character does not receive decals";
            EXPECT_FALSE(is_red(get_at(image, 0.9f, -0.9f))) << "The wall is too steep";

            ASSERT_TRUE(get_writer().set_flags(character, RECEIVER));
            const Image received = render_several();
            EXPECT_TRUE(is_red(received.get(CENTER, 90))) << "Top of the character";
        }

        TEST_F(EffectsTest, DecalsFollowTheirTarget) {
            const InstanceHandle door =
                add_box({-0.5f, 0.0f, 0.2f}, {0.5f, 0.8f, 0.05f}, InstanceFlag::Visible | InstanceFlag::CastShadow);
            const Handle<Decal> red       = create_decal(make_tint(0.9f, 0.0f, 0.0f));
            const auto          make_hole = [&](f32 x) {
                return DecalInstanceDesc{
                    .decal     = red,
                    .transform = make_box({x, 0.0f, 0.2f}, {1.4f, 0.4f, 1.0f}),
                    .target    = door,
                };
            };
            const DecalHandle hole   = add_decal(make_hole(-0.5f));
            const auto        is_red = [](const Image::Pixel& pixel) { return pixel.r > pixel.g + 50; };
            const Image       image  = render_several();
            image.save("decals_target");
            EXPECT_TRUE(is_red(get_at(image, -0.5f, 0.0f)));
            EXPECT_FALSE(is_red(get_at(image, 0.12f, 0.0f))) << "Only the door is affected";

            ASSERT_TRUE(get_writer().set_transform(door, make_box({0.5f, 0.0f, 0.2f}, {0.5f, 0.8f, 0.05f})));
            ASSERT_TRUE(get_writer().set_decal(hole, make_hole(0.5f)));
            const Image moved = render_several();
            EXPECT_TRUE(is_red(get_at(moved, 0.5f, 0.0f)));
            EXPECT_FALSE(is_red(get_at(moved, -0.5f, 0.0f)));

            // Without the door, nothing remains on the wall.
            ASSERT_TRUE(get_writer().remove_instance(door));
            EXPECT_FALSE(is_red(get_at(render_several(), 0.5f, 0.0f)));
        }

        TEST_F(EffectsTest, ManyDecalsAndFakeLightsNeedOneDrawEach) {
            constexpr u32 COLUMNS = 40;
            constexpr u32 ROWS    = 25;
            const auto    get_x   = [](u32 i) { return (static_cast<f32>(i % COLUMNS) - 19.5f) * 0.12f; };
            const auto    get_y   = [](u32 i) { return (static_cast<f32>(i / COLUMNS) - 12.0f) * 0.2f; };
            static_cast<void>(render_several());
            const u64           draws = m_device->get_stats().commands.draws;
            const Handle<Decal> red   = create_decal(make_tint(0.9f, 0.0f, 0.0f));
            const Handle<Decal> blue  = create_decal(make_tint(0.0f, 0.0f, 0.9f));
            for (u32 i = 0; i < COLUMNS * ROWS; ++i) {
                add_decal({
                    .decal     = red,
                    .transform = make_box({get_x(i), get_y(i), 0.0f}, {0.1f, 0.16f, 0.2f}),
                });
                ASSERT_TRUE(
                    get_writer().add_fake_light({
                        .position  = {get_x(i), get_y(i), 0.2f},
                        .intensity = 0.5f,
                        .range     = 0.4f,
                    })
                );
            }

            const Image image = render_several();
            image.save("decals_many");
            EXPECT_EQ(m_device->get_stats().commands.draws, draws + 2);
            EXPECT_GT(get_at(image, get_x(0), get_y(0)).r, 60);
            EXPECT_GT(get_at(image, get_x(999), get_y(999)).r, 60);
#if WG_ENABLE_NON_RETAIL
            EXPECT_EQ(m_system->get_effect_counters().decals, 1000u);
            EXPECT_EQ(m_system->get_effect_counters().fake_lights, 1000u);
#endif

            // One more than allowed hides a decal with the lowest priority and logs a warning.
            log::flush();
            EXPECT_EQ(m_sink.count, 0u);
            add_decal({
                .decal     = blue,
                .transform = make_box({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.2f}),
                .priority  = 5,
            });
            EXPECT_GT(get_at(render_several(), 0.0f, 0.0f).b, 60);
#if WG_ENABLE_NON_RETAIL
            EXPECT_EQ(m_system->get_effect_counters().dropped_decals, 1u);
#endif
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);
            m_sink.count = 0;
        }

        TEST_F(EffectsTest, FakeLightsEqualRealOnesWithoutHighlights) {
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.0f});
            constexpr Vec3    POSITION = {0.0f, 0.0f, 1.0f};
            const LightHandle real =
                get_writer().add_light({.position = POSITION, .intensity = 60.0f, .range = 3.0f}).value();
            const Image lit = render_several();
            ASSERT_TRUE(get_writer().remove_light(real));
            const FakeLightHandle fake =
                get_writer().add_fake_light({.position = POSITION, .intensity = 60.0f, .range = 3.0f}).value();
            const Image image = render_several();
            image.save("fake_light");
            EXPECT_GT(get_at(image, 0.0f, 0.0f).r, 60);
            for (const f32 x : {0.0f, 0.7f, 1.5f}) {
                // A rough surface still reflects a little.
                EXPECT_NEAR(get_at(image, x, 0.0f).r, get_at(lit, x, 0.0f).r, 12) << x;
            }

            // Inside its range, the light covers the whole view.
            m_camera.world_from_camera = make_translation({0.5f, 0.0f, 1.5f});
            EXPECT_GT(get_at(render_several(), 0.0f, 0.0f).r, 60);
            m_camera.world_from_camera = make_translation({0.0f, 0.0f, 5.0f});

            ASSERT_TRUE(
                get_writer().set_fake_light(
                    fake,
                    {.type        = LightType::Spot,
                     .position    = POSITION,
                     .intensity   = 60.0f,
                     .range       = 3.0f,
                     .outer_angle = 0.5f}
                )
            );
            const Image spot = render_several();
            EXPECT_GT(get_at(spot, 0.0f, 0.0f).r, 60);
            EXPECT_EQ(get_at(spot, 0.8f, 0.0f).r, 0);
        }

        TEST_F(EffectsTest, MarkedLampsSparkleAtEveryExposure) {
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.0f});
            const auto lamp = [&](const Vec3& center, bool sparkles) {
                const auto material = create_material(
                    {},
                    {.base_color = {0.0f, 0.0f, 0.0f}, .emission = {400.0f, 400.0f, 400.0f}, .sparkles = sparkles}
                );
                add(m_cube, material, make_box(center, {0.06f, 0.06f, 0.06f}));
            };
            lamp({-1.0f, 0.0f, 0.5f}, true);
            lamp({1.0f, 0.0f, 0.5f}, false);
            m_post_process.sparkles = {.strength = 0.5f, .size = 0.3f};
            i32 first               = 0;
            for (const f32 ev : {0.0f, 7.0f, 14.0f}) {
                m_post_process.exposure.ev = ev;
                const Image image          = render_several();
                image.save(ev == 0.0f ? "sparkles" : "sparkles_dark");

                // On a ray, beside the lamp.
                const i32 ray = get_brightness(image.get(35, CENTER));
                first         = ev == 0.0f ? ray : first;
                EXPECT_GT(ray, 20);
                EXPECT_NEAR(ray, first, 2) << "EV " << ev;
                EXPECT_EQ(get_brightness(image.get(SIZE - 1 - 35, CENTER)), 0) << "The other lamp is not marked";
            }

            // Above the threshold, everything sparkles.
            m_post_process.exposure.ev        = 7.0f;
            m_post_process.sparkles.threshold = 100.0f;
            EXPECT_GT(get_brightness(render_several().get(SIZE - 1 - 35, CENTER)), 20);
            m_post_process.sparkles.strength = 0.0f;
            EXPECT_EQ(get_brightness(render_several().get(35, CENTER)), 0);
        }

        TEST_F(EffectsTest, SparklesAreSteadyWhileTheCameraMoves) {
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.0f});
            const auto material = create_material(
                {},
                {.base_color = {0.0f, 0.0f, 0.0f}, .emission = {400.0f, 400.0f, 400.0f}, .sparkles = true}
            );
            add(m_cube, material, make_box({0.0f, 0.0f, 0.5f}, {0.1f, 0.1f, 0.02f}));
            m_post_process.sparkles      = {.strength = 0.5f, .size = 0.3f};
            m_post_process.exposure.ev   = 14.0f; // Only the sparkle is visible.
            m_post_process.anti_aliasing = AntiAliasing::Taa;

            // The lamp crosses several tiles in steps of less than a pixel.
            f64 lowest  = 1e9;
            f64 highest = 0.0;
            for (u32 i = 0; i < 80; ++i) {
                m_camera.world_from_camera = make_translation({static_cast<f32>(i) * 0.02f, 0.3f, 5.0f});
                const f64 average          = get_average(render_several(1));
                printf("%.3f ", average);
                if (i >= 3) {
                    lowest  = std::min(lowest, average);
                    highest = std::max(highest, average);
                }
            }

            EXPECT_GT(lowest, 0.3);
            EXPECT_LT(highest, lowest * 1.15);
        }

        TEST_F(EffectsTest, PlacedFlaresFadeBehindWalls) {
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.0f});
            const FlareElement elements[] = {
                {.texture = {}, .position = 0.0f, .size = 0.2f, .tint = make_tint(1.0f, 0.6f, 0.3f)},
                {.texture = {}, .position = 2.0f, .size = 0.15f, .tint = make_tint(0.2f, 0.4f, 1.0f)},
            };
            const Handle<LensFlare> lens = m_system->create_lens_flare(elements).value();
            FlareDesc               desc{
                .flare     = lens,
                .position  = {-1.0f, 0.5f, 0.5f},
                .direction = {0.0f, 0.0f, 1.0f},
                .intensity = 0.5f,
            };
            const FlareHandle flare = get_writer().add_flare(desc).value();
            const Image       image = render_several();
            image.save("flare");
            constexpr u32 X = 38;
            constexpr u32 Y = 51;
            EXPECT_GT(image.get(X, Y).r, 60);
            EXPECT_GT(image.get(X, Y).r, image.get(X, Y).b);
            EXPECT_GT(image.get(SIZE - 1 - X, SIZE - 1 - Y).b, 40) << "Opposite side of the center";

            // A wall in front lets it fade within a few images.
            const InstanceHandle cover = add_box({-0.8f, 0.4f, 1.5f}, {0.3f, 0.3f, 0.05f}, InstanceFlag::Visible);
            const i32            start = get_brightness(image.get(X, Y));
            const i32            soon  = get_brightness(render_several(2).get(X, Y));
            EXPECT_LT(soon, start);
            EXPECT_GT(soon, start / 3);
            EXPECT_LT(get_brightness(render_several(60).get(X, Y)), 3);
            ASSERT_TRUE(get_writer().remove_instance(cover));
            EXPECT_NEAR(get_brightness(render_several(90).get(X, Y)), start, 6);

            // Seen from outside of its cone.
            desc.direction  = {1.0f, 0.0f, 0.0f};
            desc.cone_angle = 0.5f;
            ASSERT_TRUE(get_writer().set_flare(flare, desc));
            EXPECT_EQ(get_average(render_several()), 0.0);
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(EffectsTest, ObjectsBeyondTheLimitsAreRefused) {
            const Handle<Decal> red = create_decal(make_tint(0.9f, 0.0f, 0.0f));
            DecalHandle         last;
            for (u32 i = 0; i < 1024; ++i) {
                last = add_decal({.decal = red, .transform = make_box({100.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f})});
            }

            log::flush();
            EXPECT_EQ(m_sink.count, 0u);
            EXPECT_EQ(get_writer().add_decal({.decal = red}).status().get_code(), StatusCode::OutOfCapacity);
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);
            m_sink.count = 0;
            static_cast<void>(render_several(1));
            EXPECT_EQ(m_scene->get_stats().decal_count, 1024u);
            EXPECT_EQ(m_system->get_effect_counters().decals, 0u) << "All are outside of the view";

            // Added and removed in the same packet.
            ASSERT_TRUE(get_writer().remove_decal(last));
            static_cast<void>(render_several(1));
            const DecalHandle again = add_decal({.decal = red});
            ASSERT_TRUE(get_writer().remove_decal(again));
            static_cast<void>(render_several(1));
            EXPECT_EQ(m_scene->get_stats().decal_count, 1023u);
            EXPECT_TRUE(get_writer().add_decal({.decal = red}));
        }
#endif

    } // namespace
} // namespace wmoge::render::test
