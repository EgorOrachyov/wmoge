// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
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

        /** @brief A white wall at z = 0 that fills the view, seen from a distance of five meters. */
        class LightsTest : public ImageTest {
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
                m_wall     = add(m_cube, m_white, make_box({0.0f, 0.0f, -0.5f}, {8.0f, 8.0f, 0.5f}));
            }

            [[nodiscard]] RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc           = ImageTest::get_system_desc();
                desc.settings.shadow_atlas_size = 1024;
                desc.settings.max_lights        = 512;
                return desc;
            }

            [[nodiscard]] static Affine3 make_box(const Vec3& center, const Vec3& half_size) {
                return math::to_affine({.translation = center, .scale = half_size});
            }

            InstanceHandle add_static(const Affine3& transform) {
                const Handle<MaterialInstance> materials[] = {m_white};
                return get_writer()
                    .add_instance({
                        .mesh      = m_cube,
                        .materials = materials,
                        .transform = transform,
                        .flags     = InstanceFlag::Visible | InstanceFlag::CastShadow | InstanceFlag::Static,
                    })
                    .value();
            }

            [[nodiscard]] PacketWriter& get_writer() { return m_scene->get_write_packet().get_writer(); }

            LightHandle add_light(const LightDesc& desc) { return get_writer().add_light(desc).value(); }

            /** @brief Render until all new textures and shadows are ready. */
            [[nodiscard]] Image render_several(u32 count = 3) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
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
            Handle<MaterialInstance> m_white;
            InstanceHandle           m_wall;
        };

        TEST_F(LightsTest, LumensGiveTheSameLightAsLux) {
            constexpr f32 LUX      = 4.0f;
            constexpr f32 DISTANCE = 2.0f;
            m_scene->get_write_packet().set_sun(
                {.direction = {0.0f, 0.0f, -1.0f}, .intensity = LUX, .casts_shadow = false}
            );
            const Image::Pixel sun = render_several().get(CENTER, CENTER);
            EXPECT_GT(get_brightness(sun), 200);

            // A lamp spreads its light over the whole sphere, a spot light as if it came from a flat surface.
            m_scene->get_write_packet().set_sun({});
            const LightHandle  light = add_light({
                .position  = {0.0f, 0.0f, DISTANCE},
                .intensity = LUX * 4.0f * PI * DISTANCE * DISTANCE,
                .range     = 100.0f,
            });
            const Image::Pixel point = render_several().get(CENTER, CENTER);
            EXPECT_NEAR(point.r, sun.r, 2);

            ASSERT_TRUE(
                get_writer().set_light(
                    light,
                    {
                        .type        = LightType::Spot,
                        .position    = {0.0f, 0.0f, DISTANCE},
                        .intensity   = LUX * PI * DISTANCE * DISTANCE,
                        .range       = 100.0f,
                        .inner_angle = 0.3f,
                        .outer_angle = 0.5f,
                    }
                )
            );
            const Image spot = render_several();
            spot.save("light_spot");
            EXPECT_NEAR(spot.get(CENTER, CENTER).r, sun.r, 2);
            EXPECT_GT(get_at(spot, 0.5f, 0.0f).r, 30);
            EXPECT_EQ(get_at(spot, 1.2f, 0.0f).r, 0) << "The light ends at the outer angle";

            ASSERT_TRUE(get_writer().remove_light(light));
            EXPECT_EQ(get_brightness(render_several().get(CENTER, CENTER)), 0);
        }

        TEST_F(LightsTest, GroupsDimLampsAndGlowingMeshes) {
            // One lamp and one glowing box on each side. Those on the right belong to the group 3.
            const Handle<MaterialInstance> glow =
                create_material({}, {.base_color = {}, .emission = {0.5f, 0.5f, 0.5f}});
            const Handle<MaterialInstance> clear =
                create_material({.blend = BlendMode::Transparent}, {.base_color = {}, .emission = {0.5f, 0.5f, 0.5f}});
            for (const f32 side : {-1.0f, 1.0f}) {
                const u8 group = side > 0.0f ? 3 : 0;
                add_light({
                    .position    = {side, -1.0f, 0.5f},
                    .intensity   = 20.0f,
                    .range       = 1.0f,
                    .light_group = group,
                    .flags       = LightFlag::CastShadow,
                });
                for (const auto& [material, y] : {std::pair(glow, 0.2f), std::pair(clear, 1.2f)}) {
                    static_cast<void>(get_writer().add_instance({
                        .mesh        = m_cube,
                        .materials   = {&material, 1},
                        .transform   = make_box({side, y, 0.1f}, {0.2f, 0.2f, 0.1f}),
                        .light_group = group,
                    }));
                }
            }

            const Image bright = render_several(4);
            bright.save("light_groups_on");
            LightGroups groups;
            groups.colors[3] = {0.0f, 0.0f, 0.0f};
            m_scene->get_write_packet().set_light_groups(groups);
            const Image dark = render(m_renderer);
            dark.save("light_groups_off");
#if WG_ENABLE_NON_RETAIL
            EXPECT_EQ(m_system->get_light_counters().updated_lights, 0u) << "Shadows stay as they are";
#endif
            for (const f32 y : {-1.0f, 0.2f, 1.2f}) {
                EXPECT_GT(get_at(bright, 1.0f, y).r, 50) << y;
                EXPECT_EQ(get_at(dark, 1.0f, y).r, 0) << y;
                EXPECT_EQ(get_at(dark, -1.0f, y).r, get_at(bright, -1.0f, y).r) << y;
            }

            groups.colors[3] = {1.0f, 0.0f, 0.0f};
            m_scene->get_write_packet().set_light_groups(groups);
            const Image red = render(m_renderer);
            for (const f32 y : {-1.0f, 0.2f, 1.2f}) {
                const Image::Pixel pixel = get_at(red, 1.0f, y);
                EXPECT_GT(pixel.r, 3 * pixel.g) << "The tone curve mixes the colors a little. Height " << y;
            }
        }

        TEST_F(LightsTest, ManyLightsAreAllVisible) {
            constexpr u32 COLUMNS = 20;
            constexpr u32 ROWS    = 10;
            const auto    get_x   = [](u32 i) { return (static_cast<f32>(i % COLUMNS) - 9.5f) * 0.25f; };
            const auto    get_y   = [](u32 i) { return (static_cast<f32>(i / COLUMNS) - 4.5f) * 0.5f; };
            for (u32 i = 0; i < COLUMNS * ROWS; ++i) {
                const Color colors[] = {{1.0f, 0.1f, 0.1f}, {0.1f, 1.0f, 0.1f}, {0.1f, 0.1f, 1.0f}};
                add_light({
                    .position  = {get_x(i), get_y(i), 0.06f},
                    .color     = colors[i % 3],
                    .intensity = 0.15f,
                    .range     = 0.12f,
                });
            }

            const Image image = render_several();
            image.save("light_many");
            for (u32 i = 0; i < COLUMNS * ROWS; ++i) {
                const Image::Pixel pixel     = get_at(image, get_x(i), get_y(i));
                const u8           channel[] = {pixel.r, pixel.g, pixel.b};
                EXPECT_GT(channel[i % 3], 60) << i;
                EXPECT_LT(channel[(i + 1) % 3], channel[i % 3]) << i;
            }

            // Nothing flickers.
            const Image next = render(m_renderer);
            for (usize i = 0; i < image.pixels.size(); ++i) {
                ASSERT_EQ(get_brightness(image.pixels[i]), get_brightness(next.pixels[i])) << i;
            }
#if WG_ENABLE_NON_RETAIL
            EXPECT_EQ(m_system->get_light_counters().visible, COLUMNS * ROWS);
            EXPECT_EQ(m_system->get_light_counters().dropped, 0u);
#endif
        }

        TEST_F(LightsTest, LightsCastShadowsInEveryDirection) {
            // A light inside a cage with one bar toward the wall.
            for (const LightType type : {LightType::Point, LightType::Spot}) {
                const InstanceHandle bar   = add(m_cube, m_white, make_box({0.0f, 0.0f, 1.0f}, {0.1f, 0.1f, 0.1f}));
                const LightHandle    light = add_light({
                    .type      = type,
                    .position  = {0.0f, 0.0f, 2.0f},
                    .intensity = type == LightType::Point ? 300.0f : 75.0f,
                    .range     = 20.0f,
                    .flags     = LightFlag::CastShadow,
                });
                // The camera looks past the bar.
                m_camera.world_from_camera = make_translation({0.8f, 0.0f, 5.0f});
                const Image image          = render_several();
                image.save(type == LightType::Point ? "light_shadow_point" : "light_shadow_spot");
                EXPECT_LT(get_brightness(get_at(image, 0.0f, 0.0f)), 20);
                EXPECT_GT(get_brightness(get_at(image, 0.35f, 0.0f)), 100);
                EXPECT_GT(get_brightness(get_at(image, 0.0f, 0.35f)), 100);
                ASSERT_TRUE(get_writer().remove_instance(bar));
                EXPECT_GT(get_brightness(get_at(render_several(), 0.0f, 0.0f)), 100);
                ASSERT_TRUE(get_writer().remove_light(light));
            }
        }

        TEST_F(LightsTest, SidesOfAPointLightMeetWithoutGaps) {
            // The borders between the sides of the light cross the wall diagonally and at its edges.
            add_light({
                .position  = {0.0f, 0.0f, 1.0f},
                .intensity = 300.0f,
                .range     = 20.0f,
                .flags     = LightFlag::CastShadow,
            });
            const Image shadowed = render_several();
            shadowed.save("light_sides");
            for (i32 y = -20; y <= 20; ++y) {
                for (i32 x = -20; x <= 20; ++x) {
                    const Image::Pixel pixel = get_at(shadowed, static_cast<f32>(x) * 0.1f, static_cast<f32>(y) * 0.1f);
                    ASSERT_GT(get_brightness(pixel), 15) << x << ", " << y;
                }
            }
        }

        TEST_F(LightsTest, TheSunCastsShadows) {
            add(m_cube, m_white, make_box({0.0f, 0.0f, 1.0f}, {0.3f, 0.3f, 0.1f}));
            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(1.0f, 0.0f, -1.0f)), .intensity = 5.0f}
            );
            const Image image = render_several();
            image.save("sun_shadow");
            EXPECT_LT(get_brightness(get_at(image, 1.0f, 0.0f)), 10);
            EXPECT_GT(get_brightness(get_at(image, 1.5f, 0.0f)), 100);
            EXPECT_GT(get_brightness(get_at(image, 1.0f, 0.5f)), 100);
            EXPECT_GT(get_brightness(get_at(image, -1.0f, 0.0f)), 100);
        }

        TEST_F(LightsTest, PatternsShapeTheBeam) {
            std::vector<u8> texels(16 * 16 * 4, 255);
            for (u32 i = 0; i < 16 * 16; ++i) {
                if (i % 16 >= 8 || i / 16 >= 8) {
                    std::fill_n(texels.begin() + i * 4, 3, u8{0}); // Only the top left corner lets light through.
                }
            }

            TextureData data;
            data.desc = {.width = 16, .height = 16, .format = TextureFormat::Rgba8Srgb};
            data.mips = std::as_bytes(Span<const u8>(texels));
            add_light({
                .type      = LightType::Spot,
                .position  = {0.0f, 0.0f, 3.0f},
                .intensity = 150.0f,
                .range     = 20.0f,
                .pattern   = m_system->create_texture(data).value(),
            });
            const Image image = render_several();
            image.save("light_pattern");
            EXPECT_GT(get_brightness(get_at(image, -0.5f, 0.5f)), 100);
            EXPECT_LT(get_brightness(get_at(image, 0.5f, 0.5f)), 10);
            EXPECT_LT(get_brightness(get_at(image, -0.5f, -0.5f)), 10);
            EXPECT_LT(get_brightness(get_at(image, 0.5f, -0.5f)), 10);
        }

        TEST_F(LightsTest, TransparentObjectsUseTheSameLights) {
            const auto glass = create_material(
                {.blend = BlendMode::Transparent},
                {.base_color = {0.8f, 0.8f, 0.8f, 1.0f}, .roughness = 1.0f}
            );
            add(m_cube, m_white, make_box({0.0f, 0.0f, 1.0f}, {0.1f, 0.1f, 0.1f}));
            add_light({
                .position  = {0.0f, 0.0f, 2.0f},
                .intensity = 300.0f,
                .range     = 20.0f,
                .flags     = LightFlag::CastShadow,
            });
            m_camera.world_from_camera = make_translation({0.8f, 0.0f, 5.0f});
            const Image opaque         = render_several();
            ASSERT_TRUE(get_writer().remove_instance(m_wall));
            add(m_cube, glass, make_box({0.0f, 0.0f, -0.5f}, {8.0f, 8.0f, 0.5f}));
            const Image transparent = render_several();
            transparent.save("light_transparent");
            for (const f32 x : {0.0f, 0.5f, 1.0f, 2.0f}) {
                EXPECT_NEAR(get_at(opaque, x, 0.0f).r, get_at(transparent, x, 0.0f).r, 4) << x;
            }
        }

        TEST_F(LightsTest, AMovingLightKeepsACleanShadow) {
            const InstanceHandle bar = add(m_cube, m_white, make_box({0.0f, 0.0f, 1.0f}, {0.1f, 4.0f, 0.1f}));
            static_cast<void>(bar);
            LightDesc desc{
                .type        = LightType::Spot,
                .intensity   = 400.0f,
                .range       = 20.0f,
                .inner_angle = 0.5f,
                .outer_angle = 0.7f,
                .flags       = LightFlag::CastShadow,
            };
            const LightHandle light = add_light(desc);
            for (u32 frame = 0; frame < 20; ++frame) {
                // A flashlight next to the camera, which walks and turns.
                const f32 offset           = static_cast<f32>(frame) * 0.021f - 0.2f;
                m_camera.world_from_camera = make_translation({offset + 2.0f, 0.0f, 5.0f});
                desc.position              = {offset, 0.0f, 4.0f};
                desc.direction             = math::normalize(Vec3(0.01f * static_cast<f32>(frame), 0.0f, -1.0f));
                ASSERT_TRUE(get_writer().set_light(light, desc));
                const Image image = render_several(frame == 0 ? 3 : 1);
                if (frame == 10) {
                    image.save("light_moving");
                }

                // The bar is a quarter of the way to the wall, so its shadow is a third wider.
                const f32 shadow = offset + (0.0f - offset) * 4.0f / 3.0f;
                EXPECT_LT(get_brightness(get_at(image, shadow, 1.0f)), 20) << frame;
                for (const f32 x : {-0.22f, 0.22f}) {
                    for (const f32 y : {-0.5f, 0.0f, 0.5f}) {
                        EXPECT_GT(get_brightness(get_at(image, shadow + x, y)), 100) << frame << ", " << x;
                    }
                }
            }
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(LightsTest, OnlyChangedShadowsAreDrawn) {
            add_static(make_box({-1.5f, 0.0f, 0.5f}, {0.1f, 0.1f, 0.1f}));
            const InstanceHandle ball = add(m_cube, m_white, make_box({1.5f, 0.0f, 0.5f}, {0.1f, 0.1f, 0.1f}));
            LightHandle          lights[2];
            for (u32 i = 0; i < 2; ++i) {
                lights[i] = add_light({
                    .type        = LightType::Spot,
                    .position    = {i == 0 ? -1.5f : 1.5f, 0.0f, 1.5f},
                    .intensity   = 50.0f,
                    .range       = 5.0f,
                    .outer_angle = 0.5f,
                    .flags       = LightFlag::CastShadow,
                });
            }

            const LightCounters& counters = m_system->get_light_counters();
            static_cast<void>(render(m_renderer));
            EXPECT_EQ(counters.updated_lights, 2u);
            EXPECT_EQ(counters.with_shadow, 2u);
            const Image before = render_several();
            EXPECT_EQ(counters.updated_lights, 0u) << "Nothing has changed";

            // The camera does not matter.
            m_camera.world_from_camera = make_translation({0.1f, 0.0f, 5.0f});
            static_cast<void>(render(m_renderer));
            EXPECT_EQ(counters.updated_lights, 0u);
            m_camera.world_from_camera = make_translation({0.0f, 0.0f, 5.0f});

            ASSERT_TRUE(get_writer().set_transform(ball, make_box({1.7f, 0.0f, 0.5f}, {0.1f, 0.1f, 0.1f})));
            const Image after = render(m_renderer);
            EXPECT_EQ(counters.updated_lights, 1u) << "Only one light reaches the object";
            EXPECT_EQ(counters.updated_static, 0u) << "The static part of the shadow stays";
            EXPECT_EQ(get_brightness(get_at(before, 2.0f, 0.0f)), get_brightness(get_at(before, 1.0f, 0.0f)));
            EXPECT_LT(get_brightness(get_at(after, 1.7f, 0.0f)), 20);
            EXPECT_GT(get_brightness(get_at(after, 1.35f, 0.0f)), 50);

            // A static object changes both parts of the tile.
            const InstanceHandle box       = add_static(make_box({1.35f, 0.2f, 0.5f}, {0.05f, 0.05f, 0.05f}));
            const Image          add_image = render(m_renderer);
            EXPECT_EQ(counters.updated_lights, 1u);
            EXPECT_EQ(counters.updated_static, 1u);
            EXPECT_LT(get_brightness(get_at(add_image, 1.27f, 0.3f)), 20);
            EXPECT_LT(get_brightness(get_at(add_image, 1.7f, 0.0f)), 20) << "The moving object keeps its shadow";

            // It must not move, but the image stays correct.
            ASSERT_TRUE(get_writer().set_transform(box, make_box({1.35f, -0.2f, 0.5f}, {0.05f, 0.05f, 0.05f})));
            const Image move_image = render(m_renderer);
            EXPECT_EQ(counters.updated_static, 1u);
            log::flush();
            EXPECT_EQ(m_sink.count, 1u) << "The warning names the mistake";
            m_sink.count = 0;
            EXPECT_LT(get_brightness(get_at(move_image, 1.27f, -0.3f)), 20);
            EXPECT_GT(get_brightness(get_at(move_image, 1.27f, 0.3f)), 50);
            ASSERT_TRUE(get_writer().remove_instance(box));
            EXPECT_GT(get_brightness(get_at(render(m_renderer), 1.27f, 0.3f)), 50);

            // The color does not need another shadow.
            static_cast<void>(render(m_renderer));
            ASSERT_TRUE(
                get_writer().set_light(
                    lights[0],
                    {
                        .type        = LightType::Spot,
                        .position    = {-1.5f, 0.0f, 1.5f},
                        .color       = {1.0f, 0.5f, 0.2f},
                        .intensity   = 40.0f,
                        .range       = 5.0f,
                        .outer_angle = 0.5f,
                        .flags       = LightFlag::CastShadow,
                    }
                )
            );
            static_cast<void>(render(m_renderer));
            EXPECT_EQ(counters.updated_lights, 0u);
        }

        TEST_F(LightsTest, LightsShareTheAtlas) {
            // Each light wants a tile of 512 texels, so four fill the atlas.
            const auto add_lamp = [&](u32 i) {
                const f32 x = static_cast<f32>(i) * 0.7f - 1.75f;
                add(m_cube, m_white, make_box({x, 0.0f, 0.4f}, {0.1f, 0.1f, 0.05f}));
                add_light({
                    .type        = LightType::Spot,
                    .position    = {x, 0.0f, 1.0f},
                    .intensity   = 20.0f,
                    .range       = 20.0f,
                    .outer_angle = 0.4f,
                    .flags       = LightFlag::CastShadow,
                });
            };
            for (u32 i = 0; i < 4; ++i) {
                add_lamp(i);
            }

            static_cast<void>(render_several());
            add_lamp(4);
            add_lamp(5);
            const Image          image    = render_several(6);
            const LightCounters& counters = m_system->get_light_counters();
            image.save("light_shared_atlas");
            EXPECT_EQ(counters.with_shadow, 6u);
            EXPECT_EQ(counters.tiles, 6u);
            EXPECT_EQ(counters.updated_lights, 0u);
            for (u32 i = 0; i < 6; ++i) {
                const f32 x = static_cast<f32>(i) * 0.7f - 1.75f;
                EXPECT_LT(get_brightness(get_at(image, x, 0.14f)), 20) << i;
                EXPECT_GT(get_brightness(get_at(image, x, 0.28f)), 50) << i;
            }
        }

        TEST_F(LightsTest, DebugViewsShowCellsAndCascades) {
            add_light({.position = {-1.0f, 0.0f, 0.2f}, .intensity = 10.0f, .range = 0.5f});
            m_scene->get_write_packet().set_sun({.direction = {0.0f, 0.0f, -1.0f}, .intensity = 1.0f});
            m_system->get_debug_view().view = DebugView::LightsPerCell;
            const Image cells               = render_several();
            cells.save("debug_cells");
            EXPECT_GT(get_at(cells, -1.0f, 0.0f).b, 100);
            EXPECT_EQ(get_brightness(get_at(cells, 1.5f, 1.5f)), 0);

            m_system->get_debug_view().view = DebugView::ShadowCascades;
            const Image cascades            = render_several();
            cascades.save("debug_cascades");
            EXPECT_GT(get_brightness(cascades.get(CENTER, CENTER)), 50);
        }
#endif

    } // namespace
} // namespace wmoge::render::test
