// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/math/transform.hpp>
#include <wmoge/render/texture_data.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <functional>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;

        /** @brief Convert numbers from 2^-14 up to 65504. Smaller ones become zero. */
        [[nodiscard]] u16 to_half(f32 value) {
            const u32 bits = std::bit_cast<u32>(value);
            const u32 sign = bits >> 16 & 0x8000;
            return std::abs(value) < 6.2e-5f ? static_cast<u16>(sign)
                                             : static_cast<u16>(sign | (((bits & 0x7FFF'FFFF) - (112u << 23)) >> 13));
        }

        /** @brief Compress a block with a single color. */
        [[nodiscard]] std::array<u64, 2> make_bc6h_block(const Color& color) {
            const auto quantize = [](f32 value) {
                return std::min<u64>(static_cast<u64>(to_half(value)) * 64 / 31 * 1024 / 65536, 1023);
            };
            const u64 r = quantize(color.r);
            const u64 g = quantize(color.g);
            const u64 b = quantize(color.b);
            // One region with two equal ends of 10 bits. All indices are zero.
            return {0x03 | r << 5 | g << 15 | b << 25 | r << 35 | g << 45 | b << 55, b >> 9};
        }

        /** @brief A white wall at z = 0 that fills the view, seen from a distance of five meters. */
        class IndirectLightTest : public ImageTest {
        protected:
            using GetLight = std::function<Color(u32 group, const Vec3u& probe)>;

            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_cube     = create_mesh(make_cube());
                m_white    = create_material({}, {.base_color = {0.8f, 0.8f, 0.8f}, .roughness = 1.0f});
                m_mirror   = create_material({}, {.base_color = WHITE, .roughness = 0.0f, .metallic = 1.0f});
            }

            [[nodiscard]] RenderSystemDesc get_system_desc() const override {
                RenderSystemDesc desc           = ImageTest::get_system_desc();
                desc.settings.max_probes        = 4096;
                desc.settings.max_probe_volumes = 8;
                return desc;
            }

            [[nodiscard]] static Affine3 make_box(const Vec3& center, const Vec3& half_size) {
                return math::to_affine({.translation = center, .scale = half_size});
            }

            [[nodiscard]] PacketWriter& get_writer() { return m_scene->get_write_packet().get_writer(); }

            InstanceHandle add_wall(Handle<MaterialInstance> material) {
                return add(m_cube, material, make_box({0.0f, 0.0f, -0.5f}, {8.0f, 8.0f, 0.5f}));
            }

            /** @param changes Light that is added along the X axis, in the same order as the groups. */
            [[nodiscard]] Handle<LightProbes> create_probes(
                const Vec3u&            counts,
                const std::vector<u8>&  groups,
                const GetLight&         get_light,
                const std::vector<f32>& changes = {}
            ) {
                std::vector<u16> values;
                for (u32 group = 0; group < groups.size(); ++group) {
                    for (u32 channel = 0; channel < 3; ++channel) {
                        for (u32 i = 0; i < counts.x * counts.y * counts.z; ++i) {
                            const Vec3u probe = {i % counts.x, i / counts.x % counts.y, i / (counts.x * counts.y)};
                            const Color color = get_light(groups[group], probe);
                            const f32   value = channel == 0 ? color.r : channel == 1 ? color.g : color.b;
                            values.push_back(to_half(value));
                            values.push_back(to_half(changes.empty() ? 0.0f : value * changes[group]));
                            values.insert(values.end(), 2, u16{0});
                        }
                    }
                }

                return m_system->create_light_probes({counts, groups, std::as_bytes(std::span(values))}).value();
            }

            [[nodiscard]] Handle<LightProbes> create_probes(const Color& color) {
                return create_probes({2, 2, 2}, {0}, [&](u32, const Vec3u&) { return color; });
            }

            ProbeVolumeHandle
            add_volume(Handle<LightProbes> probes, const Vec3& center, const Vec3& size, i32 priority = 0) {
                return get_writer().add_probe_volume({probes, make_box(center, size), priority, 0.5f}).value();
            }

            /** @brief Create a cubemap with one color for each side. */
            [[nodiscard]] Handle<Texture> create_cubemap(const std::array<Color, 6>& colors, u32 size = 256) {
                const u32   mips = size == 256 ? 7 : 1;
                TextureDesc desc{};
                desc.width  = size;
                desc.height = size;
                desc.layers = 6;
                desc.mips   = mips;
                desc.format = TextureFormat::Bc6h;
                desc.use    = TextureUse::Hdr;
                desc.cube   = true;
                std::vector<std::array<u64, 2>> blocks;
                for (u32 mip = 0; mip < mips; ++mip) {
                    const u32 count = (size >> mip) / 4;
                    for (const Color& color : colors) {
                        blocks.insert(blocks.end(), usize{count} * count, make_bc6h_block(color));
                    }
                }

                const auto texture = m_system->create_texture({desc, std::as_bytes(std::span(blocks))});
                EXPECT_TRUE(texture);
                return texture ? texture.value() : Handle<Texture>();
            }

            /** @brief Render until all new data is loaded. */
            [[nodiscard]] Image render_several(u32 count = 4) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                }

                return image;
            }

            /** @brief Show one surface with an unlit material to know how a luminance looks. */
            [[nodiscard]] Image::Pixel get_expected(const Color& luminance) {
                const auto material = create_material({.shading = ShadingModel::Unlit}, {.base_color = luminance});
                const InstanceHandle object = add(m_cube, material, make_box({0.0f, 0.0f, 4.0f}, {1.0f, 1.0f, 0.1f}));
                const Image::Pixel   result = render_several(2).get(CENTER, CENTER);
                static_cast<void>(get_writer().remove_instance(object));
                return result;
            }

            static void expect_near(const Image::Pixel& pixel, const Image::Pixel& expected, i32 tolerance = 4) {
                EXPECT_NEAR(pixel.r, expected.r, tolerance);
                EXPECT_NEAR(pixel.g, expected.g, tolerance);
                EXPECT_NEAR(pixel.b, expected.b, tolerance);
            }

            static constexpr Color WHITE = {1.0f, 1.0f, 1.0f};
            static constexpr Color BLACK = {0.0f, 0.0f, 0.0f};

            RendererHandle           m_renderer;
            Handle<Mesh>             m_cube;
            Handle<MaterialInstance> m_white;
            Handle<MaterialInstance> m_mirror;
        };

        TEST_F(IndirectLightTest, LampGroupsChangeTheLightOfProbes) {
            add_wall(m_white);
            const auto probes = create_probes({3, 2, 4}, {0, 2}, [](u32 group, const Vec3u&) {
                return group == 0 ? Color{0.5f, 0.0f, 0.0f} : Color{0.0f, 0.0f, 0.5f};
            });
            add_volume(probes, {0.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 4.0f});
            const Image both = render_several();
            both.save("probes_groups");
            expect_near(both.get(CENTER, CENTER), get_expected({0.4f, 0.0f, 0.4f}), 8);
            EXPECT_EQ(m_scene->get_stats().updated_volume_count, 0u) << "Nothing has changed";

            LightGroups groups;
            groups.colors[2] = BLACK;
            groups.colors[3] = BLACK; // The volume does not use it.
            m_scene->get_write_packet().set_light_groups(groups);
            const Image without = render(m_renderer);
            EXPECT_EQ(m_scene->get_stats().updated_volume_count, 1u);
            EXPECT_NEAR(without.get(CENTER, CENTER).r, both.get(CENTER, CENTER).r, 20);
            EXPECT_LT(without.get(CENTER, CENTER).b, 30);

            groups.colors[3] = WHITE;
            m_scene->get_write_packet().set_light_groups(groups);
            static_cast<void>(render(m_renderer));
            EXPECT_EQ(m_scene->get_stats().updated_volume_count, 0u) << "No volume uses this group";
        }

        TEST_F(IndirectLightTest, TheSkyFollowsTheEnvironment) {
            add_wall(m_white);
            add_volume(
                create_probes({2, 2, 2}, {7}, [](u32, const Vec3u&) { return WHITE; }),
                {0.0f, 0.0f, 0.0f},
                {16.0f, 16.0f, 4.0f}
            );
            m_scene->get_write_packet().set_environment(
                {.ambient_color = {0.5f, 0.2f, 0.1f}, .ambient_intensity = 1.0f}
            );
            expect_near(render_several().get(CENTER, CENTER), get_expected({0.4f, 0.16f, 0.08f}), 8);
        }

        TEST_F(IndirectLightTest, LightOfAWindowFollowsTheTimeOfDay) {
            add_wall(m_white);
            add_volume(
                create_probes({2, 2, 2}, {7}, [](u32, const Vec3u&) { return WHITE; }),
                {0.0f, 0.0f, 0.0f},
                {16.0f, 16.0f, 4.0f}
            );
            m_post_process.exposure.ev = 12.0f;
            Environment environment;
            environment.sky.mode   = SkyMode::Atmosphere;
            const auto render_hour = [&](f32 sun_height) {
                // The sun is behind the wall.
                m_scene->get_write_packet().set_sun(
                    {.direction = {0.0f, -sun_height, std::sqrt(1.0f - sun_height * sun_height)},
                     .intensity = 100'000.0f}
                );
                m_scene->get_write_packet().set_environment(environment);
                return render_several().get(CENTER, CENTER);
            };
            const Image::Pixel noon    = render_hour(0.9f);
            const Image::Pixel evening = render_hour(0.05f);
            const Image::Pixel night   = render_hour(-0.4f);
            EXPECT_GT(noon.b, noon.r);
            EXPECT_GT(noon.g, evening.g + 30);
            EXPECT_GT(evening.g, night.g + 10);
            EXPECT_LT(night.g, 5);
        }

        TEST_F(IndirectLightTest, TheReflectedSkyEndsAtVolumes) {
            // A mirror with green light in the left half. The sky is blue, and nothing comes from the ground.
            add_wall(m_mirror);
            add_volume(create_probes({0.0f, 0.5f, 0.0f}), {-8.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 4.0f});
            Environment environment;
            environment
                .sky = {.mode = SkyMode::Color, .color = {0.0f, 0.0f, 1.0f}, .intensity = 0.5f, .ground_color = BLACK};
            m_scene->get_write_packet().set_environment(environment);
            const Image image = render_several();
            image.save("probes_sky");
            expect_near(image.get(20, 30), get_expected({0.0f, 0.5f, 0.0f}), 2);
            expect_near(image.get(108, 30), get_expected({0.0f, 0.0f, 0.5f}), 2);
            EXPECT_LT(get_brightness(image.get(108, 98)), 10) << "The ground is black";

            // The border of the volume is soft.
            const Image::Pixel middle = image.get(CENTER - 5, 30);
            EXPECT_GT(middle.g, 20);
            EXPECT_GT(middle.b, 20);
        }

        TEST_F(IndirectLightTest, VolumesBlendAndCoverEachOther) {
            add_wall(m_white);
            m_scene->get_write_packet().set_environment({.ambient_color = WHITE, .ambient_intensity = 0.5f});
            add_volume(create_probes({0.5f, 0.0f, 0.0f}), {-4.0f, 0.0f, 0.0f}, {8.5f, 3.0f, 4.0f});
            add_volume(create_probes({0.0f, 0.5f, 0.0f}), {4.0f, 0.0f, 0.0f}, {8.5f, 3.0f, 4.0f});
            const Image two = render_several();
            two.save("probes_two_volumes");
            EXPECT_LT(two.get(20, CENTER).g, 45);
            EXPECT_LT(two.get(108, CENTER).r, 45);
            EXPECT_GT(two.get(CENTER, CENTER).r, 60);
            EXPECT_GT(two.get(CENTER, CENTER).g, 60);
            EXPECT_GT(two.get(20, 4).b, 100) << "Light of the environment outside of all volumes";

            // The color never jumps.
            for (u32 x = 1; x < SIZE; ++x) {
                EXPECT_LT(std::abs(two.get(x, CENTER).r - two.get(x - 1, CENTER).r), 40) << x;
            }

            const ProbeVolumeHandle blue =
                add_volume(create_probes({0.0f, 0.0f, 0.5f}), {0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 4.0f}, 1);
            const Image::Pixel covered = render_several().get(CENTER, CENTER);
            EXPECT_LT(covered.r + covered.g, 90);
            EXPECT_GT(covered.b, 100);
            EXPECT_EQ(m_scene->get_stats().probe_volume_count, 3u);

            ASSERT_TRUE(get_writer().remove_probe_volume(blue));
            expect_near(render_several().get(CENTER, CENTER), two.get(CENTER, CENTER), 1);
        }

        TEST_F(IndirectLightTest, ProbesLightAllObjectsAlike) {
            add_wall(m_white);
            const auto glass = create_material(
                {.blend = BlendMode::Transparent},
                {.base_color = {0.8f, 0.8f, 0.8f, 1.0f}, .roughness = 1.0f}
            );
            const InstanceHandle moving = add(m_cube, m_white, make_box({-2.0f, 0.0f, 0.1f}, {0.5f, 0.5f, 0.1f}));
            add(m_cube, glass, make_box({2.0f, 0.0f, 0.1f}, {0.5f, 0.5f, 0.1f}));
            add_volume(create_probes({0.3f, 0.5f, 0.2f}), {0.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 4.0f});
            static_cast<void>(render_several());
            ASSERT_TRUE(get_writer().set_transform(moving, make_box({-1.0f, 0.0f, 0.1f}, {0.5f, 0.5f, 0.1f})));
            const Image image = render(m_renderer);
            image.save("probes_objects");
            for (u32 x = 4; x < SIZE; x += 8) {
                expect_near(image.get(x, CENTER), image.get(CENTER, 10), 2);
            }
        }

        TEST_F(IndirectLightTest, ProbesKnowTheDirectionOfLight) {
            add(create_mesh(make_sphere()), m_white, make_translation({}));
            const auto probes = create_probes({2, 2, 2}, {0}, [](u32, const Vec3u&) { return WHITE; }, {1.5f});
            add_volume(probes, {0.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 16.0f});
            const Image image = render_several();
            image.save("probes_direction");
            EXPECT_GT(image.get(CENTER + 15, CENTER).r, image.get(CENTER, CENTER).r + 15);
            EXPECT_GT(image.get(CENTER, CENTER).r, image.get(CENTER - 15, CENTER).r + 15);
        }

        TEST_F(IndirectLightTest, CubemapsShowTheRoom) {
            add_wall(m_mirror);
            LightGroups groups;
            const auto  cubemap = create_cubemap({
                Color{1.0f, 0.0f, 0.0f},
                {0.0f, 1.0f, 0.0f},
                {0.0f, 0.0f, 1.0f},
                {0.0f, 1.0f, 1.0f},
                {1.0f, 1.0f, 0.0f},
                {1.0f, 0.0f, 1.0f},
            });
            add_volume(create_probes({0.5f, 0.5f, 0.5f}), {0.0f, 0.0f, 0.0f}, {16.0f, 16.0f, 16.0f});
            const Color        no_cubemap_light = {0.5f, 0.5f, 0.5f};
            const Image::Pixel gray             = render_several().get(CENTER, CENTER);
            expect_near(gray, get_expected(no_cubemap_light), 8);

            const ReflectionProbeHandle probe =
                get_writer().add_reflection_probe({cubemap, make_box({}, {16.0f, 16.0f, 16.0f}), 0.5f}).value();
            const Image image = render_several();
            image.save("reflections_cubemap");
            EXPECT_EQ(m_scene->get_stats().reflection_probe_count, 1u);
            expect_near(image.get(CENTER, CENTER), get_expected({0.5f, 0.5f, 0.0f}), 8);

            // In a narrow room, rays to the side hit its walls: 1.5 meters away instead of 8.
            ASSERT_TRUE(get_writer().set_reflection_probe(probe, {cubemap, make_box({}, {3.0f, 16.0f, 16.0f}), 0.05f}));
            const Image narrow = render_several(2);
            narrow.save("reflections_narrow_room");
            expect_near(narrow.get(CENTER, CENTER), get_expected({0.5f, 0.5f, 0.0f}), 8);
            expect_near(narrow.get(CENTER + 32, CENTER), get_expected({0.5f, 0.0f, 0.0f}), 8);
            expect_near(narrow.get(CENTER - 32, CENTER), get_expected({0.0f, 0.5f, 0.0f}), 8);

            groups.colors[0] = BLACK;
            m_scene->get_write_packet().set_light_groups(groups);
            const Image::Pixel dark = render_several(2).get(CENTER, CENTER);
            EXPECT_LT(dark.r + dark.g + dark.b, 10) << "Reflections lose the light of their lamps";
        }

        TEST_F(IndirectLightTest, OtherCubemapsAreRejected) {
            add_wall(m_mirror);
            std::array<Color, 6> colors;
            colors.fill(WHITE);
            static_cast<void>(
                get_writer().add_reflection_probe({create_cubemap(colors, 64), make_box({}, {16.0f, 16.0f, 16.0f})})
            );
            static_cast<void>(render_several());
            log::flush();
            EXPECT_EQ(m_sink.count, 1u);
            m_sink.count = 0;
        }

        /** @brief A floor below the camera with a bright box that stands on it. */
        class ScreenReflectionTest : public IndirectLightTest {
        protected:
            void SetUp() override {
                IndirectLightTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                add(m_cube, m_mirror, make_box({0.0f, -1.5f, 0.0f}, {20.0f, 0.5f, 20.0f}));
                const auto red = create_material({.shading = ShadingModel::Unlit}, {.base_color = {0.8f, 0.0f, 0.0f}});
                m_box          = add(m_cube, red, make_box({0.0f, 0.0f, -2.0f}, {1.0f, 1.0f, 0.5f}));
                m_scene->get_write_packet().set_environment(
                    {.ambient_color = {0.0f, 0.0f, 1.0f}, .ambient_intensity = 0.5f}
                );
            }

            InstanceHandle m_box;
        };

        TEST_F(ScreenReflectionTest, TheImageCoversCubemaps) {
            const Image without = render_several();
            without.save("reflections_off");
            m_post_process.reflections.screen_space = true;
            const Image with                        = render_several();
            with.save("reflections_image");

            // The box stands on the floor, so its mirror image starts right below it.
            const u32 row = 92;
            EXPECT_GT(with.get(CENTER, row).r, 150);
            EXPECT_LT(with.get(CENTER, row).b, 60);
            EXPECT_LT(without.get(CENTER, row).r, 50);
            EXPECT_GT(without.get(CENTER, row).b, 100);

            // Beside it, rays leave the image and find the environment.
            expect_near(with.get(4, row), without.get(4, row), 2);
            m_post_process.reflections.max_roughness = 0.0f;
            expect_near(render_several().get(CENTER, row), without.get(CENTER, row), 0);
        }

        TEST_F(ScreenReflectionTest, RoughReflectionsDoNotFlicker) {
            const auto rough = create_material({}, {.base_color = WHITE, .roughness = 0.3f, .metallic = 1.0f});
            add(m_cube, rough, make_box({0.0f, -1.45f, 0.0f}, {20.0f, 0.5f, 20.0f}));
            m_post_process.reflections.screen_space = true;
            m_live_settings.anti_aliasing           = AntiAliasing::Taa;
            Image previous                          = render_several(32);
            previous.save("reflections_rough");
            EXPECT_GT(previous.get(CENTER, 92).r, 40);
            for (u32 i = 0; i < 8; ++i) {
                const Image next    = render(m_renderer);
                i32         largest = 0;
                for (usize k = 0; k < next.pixels.size(); ++k) {
                    largest = std::max(largest, std::abs(next.pixels[k].r - previous.pixels[k].r));
                }

                EXPECT_LE(largest, 12) << i;
                previous = next;
            }

            // Old reflections fade after their object has gone.
            ASSERT_TRUE(get_writer().remove_instance(m_box));
            EXPECT_LT(render_several(32).get(CENTER, 92).r, previous.get(CENTER, 92).r / 2);
        }

    } // namespace
} // namespace wmoge::render::test
