// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

#include <algorithm>
#include <cstdlib>

namespace wmoge::render::test {
    namespace {

#if WG_ENABLE_NON_RETAIL
        constexpr u32 CENTER = 64;
#endif

        class RendererDeferredTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_deferred = m_system->create_renderer({.implementation = "deferred"_sid, .target = target}).value();
                m_preview  = m_system->create_renderer({.implementation = "preview"_sid, .target = target}).value();
            }

            /** @brief Return the number of pixels that differ by more than the tolerance in any channel. */
            [[nodiscard]] static u32 count_differences(const Image& lhs, const Image& rhs, i32 tolerance) {
                u32 count = 0;
                for (usize i = 0; i < lhs.pixels.size(); ++i) {
                    const Image::Pixel& a = lhs.pixels[i];
                    const Image::Pixel& b = rhs.pixels[i];
                    const i32 difference  = std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)});
                    count += difference > tolerance ? 1 : 0;
                }

                return count;
            }

            [[nodiscard]] Handle<MaterialInstance> create_cutout() {
                std::vector<u8> texels(64 * 64 * 4, 255);
                for (u32 i = 0; i < 64 * 64; ++i) {
                    const bool is_hole = ((i % 64) / 16 + i / 64 / 16) % 2 == 0;
                    texels[i * 4 + 3]  = is_hole ? 0 : 255;
                }

                TextureData data;
                data.desc = {.width = 64, .height = 64, .format = TextureFormat::Rgba8Srgb};
                data.mips = std::as_bytes(Span<const u8>(texels));
                m_texture = m_system->create_texture(data).value();
                return create_material(
                    {.blend = BlendMode::Cutout, .two_sided = true},
                    {.base_color = {0.9f, 0.3f, 0.1f}, .base_color_texture = m_texture}
                );
            }

            RendererHandle  m_deferred;
            RendererHandle  m_preview;
            Handle<Texture> m_texture;
        };

        TEST_F(RendererDeferredTest, MatchesThePreviewRenderer) {
            const Handle<Mesh> sphere = create_mesh(make_sphere());
            const Handle<Mesh> cube   = create_mesh(make_cube());
            for (i32 i = 0; i < 9; ++i) {
                const auto  column   = static_cast<f32>(i % 3);
                const auto  row      = static_cast<f32>(i / 3);
                const Color color    = {0.9f, 0.5f + 0.2f * column, 0.2f};
                const auto  material = create_material(
                    {},
                    {.base_color = color, .roughness = 0.2f + column * 0.3f, .metallic = row * 0.5f}
                );
                add(sphere, material, make_translation({column * 2.0f - 2.0f, row * 2.0f - 2.0f, -1.0f}));
            }

            const auto place = [](const Vec3& position, f32 scale) {
                return math::to_affine({
                    .translation = position,
                    .rotation    = math::from_axis_angle({0.0f, 1.0f, 0.0f}, 0.6f),
                    .scale       = {scale, scale, scale},
                });
            };
            add(cube, create_material({}, {.emission = {0.0f, 0.5f, 1.0f}}), place({0.0f, 0.0f, -4.0f}, 1.0f));
            add(cube,
                create_material({.shading = ShadingModel::Unlit}, {.base_color = {0.5f, 0.1f, 0.5f}}),
                place({1.0f, 1.0f, 1.5f}, 0.3f));
            add(create_mesh(make_quad()), create_cutout(), make_translation({-1.0f, 1.0f, 0.5f}));
            add(cube,
                create_material({.blend = BlendMode::Transparent}, {.base_color = {0.2f, 0.9f, 0.3f, 0.5f}}),
                place({-1.0f, -1.0f, 1.0f}, 0.4f));
            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(-0.5f, -1.0f, -0.7f)), .intensity = 4.0f, .casts_shadow = false}
                // The preview has no shadows.
            );
            m_scene->get_write_packet().set_environment(
                {.ambient_color = {0.5f, 0.7f, 1.0f}, .ambient_intensity = 0.3f}
            );

            Image preview  = render(m_preview);
            Image deferred = render(m_deferred);
            preview        = render(m_preview); // The texture has arrived.
            deferred       = render(m_deferred);
            preview.save("match_preview");
            deferred.save("match_deferred");
            EXPECT_GT(
                count_differences(
                    deferred,
                    Image{.width = SIZE, .height = SIZE, .pixels = std::vector<Image::Pixel>(SIZE * SIZE)},
                    8
                ),
                SIZE * SIZE / 2
            );
            // The G-buffer rounds normals and colors, which shows in small highlights.
            EXPECT_LT(count_differences(deferred, preview, 3), SIZE * SIZE / 50);
            EXPECT_LT(count_differences(deferred, preview, 12), SIZE * SIZE / 500);
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(RendererDeferredTest, MirroredObjectsLookLikeOthers) {
            // A cube is its own mirror image. Only wrong sides and normals make a difference.
            constexpr EngineMaterialDesc DESCS[] = {
                {},
                {.two_sided = true},
                {.blend = BlendMode::Transparent},
                {.blend = BlendMode::Additive},
            };
            const Handle<Mesh> cube  = create_mesh(make_cube());
            const auto         place = [](usize i, f32 sign) {
                return math::to_affine({
                    .translation = {static_cast<f32>(i % 2) * 2.0f - 1.0f, static_cast<f32>(i / 2) * 2.0f - 1.0f, 0.0f},
                    .rotation    = math::from_axis_angle({0.6f, 0.8f, 0.0f}, 0.7f),
                    .scale       = {0.5f * sign, 0.5f, 0.5f},
                });
            };
            std::vector<InstanceHandle> handles;
            for (usize i = 0; i < std::size(DESCS); ++i) {
                const auto material = create_material(DESCS[i], {.base_color = {0.8f, 0.5f, 0.3f, 0.6f}});
                handles.push_back(add(cube, material, place(i, 1.0f)));
            }

            m_scene->get_write_packet().set_sun(
                {.direction = math::normalize(Vec3(-0.5f, -1.0f, -0.7f)), .intensity = 4.0f}
            );
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.3f});
            const auto draw = [&](RendererHandle renderer) {
                Image image;
                for (u32 i = 0; i < 4; ++i) {
                    image = render(renderer);
                }

                return image;
            };
            const auto turn = [&](f32 sign) {
                for (usize i = 0; i < handles.size(); ++i) {
                    ASSERT_TRUE(m_scene->get_write_packet().get_writer().set_transform(handles[i], place(i, sign)));
                }
            };
            for (const RendererHandle renderer : {m_preview, m_deferred}) {
                turn(1.0f);
                const Image normal = draw(renderer);
                turn(-1.0f);
                const Image mirrored = draw(renderer);
                mirrored.save(renderer == m_preview ? "mirrored_preview" : "mirrored_deferred");
                EXPECT_GT(get_average(normal), 10.0);
                EXPECT_LE(count_differences(normal, mirrored, 3), 20u);
            }
        }

        TEST_F(RendererDeferredTest, DebugViewsShowTheSurface) {
            const auto material = create_material(
                {},
                {.base_color = {0.5f, 0.0f, 0.25f},
                 .roughness  = 0.75f,
                 .metallic   = 0.25f,
                 .specular   = 1.0f,
                 .emission   = {0.0f, 1.0f, 0.0f}}
            );
            const InstanceHandle quad = add(create_mesh(make_quad()), material, {});
            m_scene->get_write_packet().set_environment({.ambient_intensity = 1.0f});
            m_post_process.exposure.ev = 0.0f;

            const auto show = [&](DebugView view) {
                m_system->get_debug_view().view = view;
                return render(m_deferred);
            };
            const auto expect_color = [](const Image::Pixel& pixel, i32 r, i32 g, i32 b) {
                EXPECT_NEAR(pixel.r, r, 2);
                EXPECT_NEAR(pixel.g, g, 2);
                EXPECT_NEAR(pixel.b, b, 2);
            };
            expect_color(show(DebugView::BaseColor).get(CENTER, CENTER), 188, 0, 137);
            expect_color(show(DebugView::BaseColor).get(2, 2), 0, 0, 0);
            expect_color(show(DebugView::Normal).get(CENTER, CENTER), 128, 128, 255);
            expect_color(show(DebugView::Roughness).get(CENTER, CENTER), 191, 191, 191);
            expect_color(show(DebugView::Metallic).get(CENTER, CENTER), 64, 64, 64);
            expect_color(show(DebugView::Specular).get(CENTER, CENTER), 255, 255, 255);
            expect_color(show(DebugView::Occlusion).get(CENTER, CENTER), 255, 255, 255);
            EXPECT_GT(show(DebugView::Emission).get(CENTER, CENTER).g, 200);
            expect_color(show(DebugView::DirectLight).get(CENTER, CENTER), 0, 0, 0);
            EXPECT_GT(show(DebugView::IndirectLight).get(CENTER, CENTER).r, 50);
            EXPECT_GT(show(DebugView::ShadingModel).get(CENTER, CENTER).r, 0);
            EXPECT_GT(show(DebugView::Overdraw).get(CENTER, CENTER).r, 40);

            // Gray stands still.
            expect_color(show(DebugView::Motion).get(CENTER, CENTER), 128, 128, 128);
            const f32 pixels_per_meter = SIZE / (2.0f * std::tan(0.5f) * 5.0f);
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().set_transform(
                quad,
                make_translation({4.0f / pixels_per_meter, 0.0f, 0.0f})
            ));
            expect_color(show(DebugView::Motion).get(CENTER, CENTER), 191, 128, 128);
            expect_color(show(DebugView::Motion).get(CENTER, CENTER), 128, 128, 128);
            m_camera.world_from_camera = make_translation({0.0f, 2.0f / pixels_per_meter, 5.0f});
            expect_color(show(DebugView::Motion).get(CENTER, CENTER), 128, 159, 128);

            m_system->get_debug_view().depth_range = 10.0f;
            expect_color(show(DebugView::Depth).get(CENTER, CENTER), 188, 188, 188);

            u32 lines = 0;
            for (const Image::Pixel& pixel : show(DebugView::Wireframe).pixels) {
                lines += pixel.g > 100 ? 1 : 0;
            }

            EXPECT_GT(lines, 100u);
            EXPECT_LT(lines, 400u);
        }

        TEST_F(RendererDeferredTest, TextureViewerShowsTexturesByName) {
            const auto material =
                create_material({.shading = ShadingModel::Unlit}, {.base_color = {0.25f, 0.5f, 1.0f}});
            add(create_mesh(make_quad()), material, {});
            DebugViewDesc& view = m_system->get_debug_view();
            view.view           = DebugView::Texture;
            view.texture.assign("light");
            m_post_process.exposure.ev = -0.2630344f; // A factor of one.
            const auto color           = render(m_deferred).get(CENTER, CENTER);
            EXPECT_NEAR(color.r, 137, 2);
            EXPECT_NEAR(color.g, 188, 2);
            EXPECT_NEAR(color.b, 255, 2);

            view.channel    = DebugChannel::Green;
            view.minimum    = 0.25f;
            view.maximum    = 1.25f;
            const auto gray = render(m_deferred).get(CENTER, CENTER);
            EXPECT_NEAR(gray.r, 137, 2);
            EXPECT_NEAR(gray.b, 137, 2);

            view.texture.assign("missing");
            EXPECT_EQ(render(m_deferred).get(CENTER, CENTER).r, 0);
        }

        TEST_F(RendererDeferredTest, MeasuresEachPass) {
            for (u32 i = 0; i < 4; ++i) {
                static_cast<void>(render(m_deferred));
            }

            bool has_lighting = false;
            for (const rhi::RegionTime& region : m_device->get_region_times()) {
                EXPECT_GE(region.milliseconds, 0.0f);
                EXPECT_LT(region.milliseconds, 100.0f);
                has_lighting |= StringView(region.name) == "lighting";
            }

            EXPECT_TRUE(has_lighting);
        }
#endif

    } // namespace
} // namespace wmoge::render::test
