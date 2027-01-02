// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <wmoge/core/config.hpp>
#include <wmoge/fsr/fsr_upscaler.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER       = 64;
        constexpr f32 SMALL_SCALE  = 0.67f;
        constexpr u32 SETTLE_COUNT = 48; ///< Images until a still scene stops changing.

        class FsrTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                std::ifstream file(std::filesystem::path(WG_TEST_FSR_SHADERS), std::ios::binary);
                ASSERT_TRUE(file) << "Build the target wmoge_shaders first";
                const std::string bytes{std::istreambuf_iterator<char>(file), {}};
                m_fsr_library.resize(bytes.size() / sizeof(u64) + 1);
                std::memcpy(m_fsr_library.data(), bytes.data(), bytes.size());
                m_system->set_upscaler(
                    fsr::get_upscaler_type(std::as_bytes(Span<const u64>(m_fsr_library)).first(bytes.size()))
                );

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

            void select(AntiAliasing type, f32 scale) {
                m_post_process.anti_aliasing = type;
                m_live_settings.render_scale = scale;
            }

            [[nodiscard]] Image render_several(u32 count) {
                Image image;
                for (u32 i = 0; i < count; ++i) {
                    image = render(m_renderer);
                }

                return image;
            }

            [[nodiscard]] Handle<MaterialInstance> create_color(const Color& color) {
                return create_material({.shading = ShadingModel::Unlit}, {.base_color = color});
            }

            void add_background() {
                add(m_cube,
                    create_color({0.05f, 0.05f, 0.08f}),
                    math::to_affine({.translation = {0.0f, 0.0f, -3.0f}, .scale = {20.0f, 20.0f, 0.1f}}));
            }

            /** @brief Add objects with many edges and bars that are thinner than a pixel of the small image. */
            void add_shapes() {
                add_background();
                for (i32 i = 0; i < 6; ++i) {
                    const auto x = static_cast<f32>(i);
                    add(i % 2 == 0 ? m_cube : m_sphere,
                        create_color({0.9f, 0.1f + 0.15f * x, 0.8f - 0.15f * x}),
                        math::to_affine({
                            .translation = {x * 0.8f - 2.0f, 0.9f - 0.3f * static_cast<f32>(i % 3), -0.5f},
                            .rotation    = math::from_axis_angle({0.0f, 0.0f, 1.0f}, 0.3f * x + 0.1f),
                            .scale       = {0.5f, 0.5f, 0.5f},
                        }));
                }

                const auto white = create_color({1.0f, 1.0f, 1.0f});
                for (i32 i = 0; i < 5; ++i) {
                    add(m_cube,
                        white,
                        math::to_affine({
                            .translation = {0.0f, -0.8f - 0.25f * static_cast<f32>(i), 0.0f},
                            .rotation    = math::from_axis_angle({0.0f, 0.0f, 1.0f}, 0.04f * static_cast<f32>(i)),
                            .scale       = {4.0f, 0.03f, 0.03f},
                        }));
                }
            }

            RendererSettings m_live_settings;
            RendererHandle   m_renderer;
            Handle<Mesh>     m_cube;
            Handle<Mesh>     m_sphere;
            std::vector<u64> m_fsr_library;
        };

        TEST_F(FsrTest, ShowsMoreDetailsThanTheSmallImage) {
            add_shapes();
            select(AntiAliasing::None, 2.0f);
            const Image reference = render_several(2);
            reference.save("fsr_reference");
            for (const f32 scale : {0.5f, SMALL_SCALE, 1.0f}) {
                select(AntiAliasing::None, scale);
                const Image simple = render_several(2);
                select(AntiAliasing::Taa, scale);
                const Image taa = render_several(SETTLE_COUNT);
                select(AntiAliasing::Fsr, scale);
                const Image image = render_several(SETTLE_COUNT);
                const auto  name  = std::to_string(static_cast<i32>(scale * 100.0f));
                simple.save(("fsr_off_" + name).c_str());
                taa.save(("fsr_taa_" + name).c_str());
                image.save(("fsr_on_" + name).c_str());
                const f64 error = get_squared_difference(image, reference);
                std::printf(
                    "[scale] %.2f: none %.0f, TAA %.0f, FSR %.0f\n",
                    static_cast<f64>(scale),
                    get_squared_difference(simple, reference),
                    get_squared_difference(taa, reference),
                    error
                );
                EXPECT_LT(error, get_squared_difference(simple, reference) * 0.5) << "Scale " << scale;
                if (scale < 1.0f) {
                    EXPECT_LT(error, get_squared_difference(taa, reference)) << "Scale " << scale;
                }
            }
        }

        TEST_F(FsrTest, ThinObjectsAreStable) {
            add_shapes();
            i32 largest[2] = {};
            f64 average[2] = {};
            for (u32 type = 0; type < 2; ++type) {
                select(type == 0 ? AntiAliasing::Taa : AntiAliasing::Fsr, SMALL_SCALE);
                Image previous = render_several(SETTLE_COUNT);
                for (u32 i = 0; i < 36; ++i) {
                    const Image next = render(m_renderer);
                    largest[type]    = std::max(largest[type], get_largest_difference(previous, next));
                    average[type]    = std::max(average[type], get_difference(previous, next));
                    previous         = next;
                }
            }

            std::printf(
                "[flicker] TAA %d, average %.2f. FSR %d, average %.2f\n",
                largest[0],
                average[0],
                largest[1],
                average[1]
            );
            EXPECT_LE(largest[1], 48);
            EXPECT_LT(average[1], 0.5);
        }

        TEST_F(FsrTest, MovingObjectsLeaveNoGhosts) {
            const InstanceHandle object =
                add(m_cube, create_color({2.0f, 2.0f, 2.0f}), make_translation({-2.0f, 0.0f, 0.0f}));
            add_background();
            select(AntiAliasing::Fsr, SMALL_SCALE);
            Image     image      = render_several(8);
            const i32 background = get_brightness(image.get(CENTER, 8));
            for (u32 i = 1; i <= 16; ++i) {
                const f32 x = -2.0f + 0.2f * static_cast<f32>(i);
                ASSERT_TRUE(
                    m_scene->get_write_packet().get_writer().set_transform(object, make_translation({x, 0.0f, 0.0f}))
                );
                image = render(m_renderer);
                const f32 pixels_per_meter =
                    static_cast<f32>(SIZE) * 0.5f / (std::tan(m_camera.vertical_fov * 0.5f) * 4.0f);
                const i32 edge = static_cast<i32>(static_cast<f32>(CENTER) + (x - 1.0f) * pixels_per_meter) - 4;
                for (i32 column = std::max(edge - 30, 0); column < edge; ++column) {
                    EXPECT_NEAR(get_brightness(image.get(static_cast<u32>(column), CENTER)), background, 12)
                        << "Image " << i << ", column " << column;
                }
            }

            image.save("fsr_ghosts");
        }

        TEST_F(FsrTest, FollowsTheCamera) {
            add_shapes();
            select(AntiAliasing::Fsr, SMALL_SCALE);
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

            const Image standing = render_several(SETTLE_COUNT);
            moving.save("fsr_moving");
            standing.save("fsr_standing");
            EXPECT_LT(get_difference(moving, standing), 4.0);
        }

        TEST_F(FsrTest, ParticlesDoNotSmear) {
            add_background();
            const auto glass = create_material(
                {.blend = BlendMode::Transparent, .shading = ShadingModel::Unlit},
                {.base_color = {1.0f, 1.0f, 1.0f, 0.6f}}
            );
            const auto get_place = [](f32 x) {
                return math::to_affine({.translation = {x, 0.0f, 0.0f}, .scale = {0.3f, 0.3f, 0.3f}});
            };
            const InstanceHandle particle = add(m_cube, glass, get_place(-2.0f));
            select(AntiAliasing::Fsr, SMALL_SCALE);
            static_cast<void>(render_several(16));
            for (u32 i = 1; i <= 12; ++i) {
                ASSERT_TRUE(m_scene->get_write_packet().get_writer().set_transform(
                    particle,
                    get_place(-2.0f + 0.3f * static_cast<f32>(i))
                ));
                static_cast<void>(render(m_renderer));
            }

            // The particle moved far away from its places two and more images ago.
            const Image moving = render(m_renderer);
            moving.save("fsr_particle");
            const Image standing = render_several(SETTLE_COUNT);
            EXPECT_LT(get_largest_difference(moving, standing), 60);
            EXPECT_LT(get_difference(moving, standing), 0.5);
        }

        TEST_F(FsrTest, ExposureChangesLeaveNoTraces) {
            add_shapes();
            select(AntiAliasing::Fsr, SMALL_SCALE);
            static_cast<void>(render_several(SETTLE_COUNT));
            m_post_process.exposure.ev = -2.0f;
            const Image bright         = render(m_renderer);
            const Image later          = render_several(SETTLE_COUNT);
            EXPECT_LT(get_difference(bright, later), 2.0);

            // Only the GPU knows the exposure now.
            m_post_process.exposure = {.min_ev = -4.0f, .max_ev = 10.0f, .mode = ExposureMode::Automatic};
            static_cast<void>(render_several(SETTLE_COUNT));
            EXPECT_LT(get_difference(render(m_renderer), render(m_renderer)), 0.5);
        }

        TEST_F(FsrTest, SwitchesWithoutErrors) {
            add_shapes();
            m_post_process.bloom.strength             = 0.05f;
            m_post_process.sparkles                   = {.strength = 1.0f, .threshold = 1.0f};
            m_post_process.depth_of_field             = {.focus_distance = 5.0f, .enabled = true};
            m_post_process.motion_blur.shutter_time   = 0.01f;
            m_post_process.reflections.screen_space   = true;
            m_post_process.ambient_occlusion.strength = 1.0f;
            select(AntiAliasing::Taa, 1.0f);
            const Image full = render_several(SETTLE_COUNT);
            for (const f32 scale : {1.0f, 0.5f, 0.77f, 1.5f, SMALL_SCALE}) {
                select(AntiAliasing::Fsr, scale);
                const Image image = render_several(SETTLE_COUNT);
                image.save("fsr_effects");
                EXPECT_LT(get_difference(full, image), 5.0) << "Scale " << scale;
                select(AntiAliasing::Taa, scale);
                static_cast<void>(render_several(2));
                select(AntiAliasing::None, scale);
                static_cast<void>(render_several(1));
            }

#if WG_ENABLE_NON_RETAIL
            select(AntiAliasing::Fsr, SMALL_SCALE);
            for (u32 view = 0; view < static_cast<u32>(DebugView::Count); ++view) {
                m_system->get_debug_view().view = static_cast<DebugView>(view);
                static_cast<void>(render_several(2));
            }

            m_system->get_debug_view().view = DebugView::None;
#endif

            // Windows of any size, even smaller than one group of a shader.
            select(AntiAliasing::Fsr, SMALL_SCALE);
            const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
            for (const u32 size : {SIZE - 1, 33u, 7u, 1u}) {
                ASSERT_TRUE(m_system->get_renderer(m_renderer)
                                .set_target({.width = size, .height = size, .format = target.format}));
                create_target(size);
                static_cast<void>(render_several(3));
            }
        }

    } // namespace
} // namespace wmoge::render::test
