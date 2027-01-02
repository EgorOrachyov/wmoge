// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "image_test.hpp"

namespace wmoge::render::test {
    namespace {

        constexpr u32 CENTER = 64;

        class RendererPreviewTest : public ImageTest {
        protected:
            void SetUp() override {
                ImageTest::SetUp();
                if (IsSkipped() || HasFatalFailure()) {
                    return;
                }

                const RenderTarget target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
                m_renderer = m_system->create_renderer({.target = target}).value();
                m_quad     = create_mesh(make_quad());
                m_cube     = create_mesh(make_cube());
            }

            [[nodiscard]] Handle<MaterialInstance>
            create_unlit(const Color& color, BlendMode blend = BlendMode::Opaque, bool two_sided = false) {
                return create_material(
                    {.blend = blend, .shading = ShadingModel::Unlit, .two_sided = two_sided},
                    {.base_color = color}
                );
            }

            RendererHandle m_renderer;
            Handle<Mesh>   m_quad;
            Handle<Mesh>   m_cube;
        };

        constexpr Color RED(4.0f, 0.0f, 0.0f);
        constexpr Color GREEN(0.0f, 4.0f, 0.0f);
        constexpr Color BLUE(0.0f, 0.0f, 4.0f);

        TEST_F(RendererPreviewTest, DrawsTheNearestSurface) {
            // The order of creation is the opposite of the order in depth.
            add(m_quad, create_unlit(RED), make_translation({0.0f, 0.0f, 1.0f}));
            const InstanceHandle behind = add(m_quad, create_unlit(GREEN), make_translation({0.5f, 0.0f, 0.0f}));
            add(m_quad, create_unlit(BLUE), make_translation({0.0f, 1.0f, -1.0f}));
            const Image image = render(m_renderer);
            image.save("nearest");

            const auto center = image.get(CENTER, CENTER);
            EXPECT_GT(center.r, 200);
            EXPECT_GT(center.r, center.g + 60) << "Bright colors lose saturation, but the strongest stays";
            const auto right = image.get(CENTER + 31, CENTER);
            EXPECT_GT(right.g, 200);
            EXPECT_GT(right.g, right.r + 60);
            const auto top = image.get(CENTER, CENTER - 34);
            EXPECT_GT(top.b, 200) << "The image is upside down or wrong in depth";
            const auto corner = image.get(1, 1);
            EXPECT_EQ(corner.r + corner.g + corner.b, 0);

            ASSERT_TRUE(m_scene->get_write_packet().get_writer().remove_instance(behind));
            EXPECT_EQ(render(m_renderer).get(CENTER + 31, CENTER).g, 0);
        }

        TEST_F(RendererPreviewTest, MovesAndHidesObjects) {
            const InstanceHandle handle = add(m_quad, create_unlit(RED), {});
            EXPECT_GT(render(m_renderer).get(CENTER, CENTER).r, 200);
            EXPECT_GT(render(m_renderer).get(CENTER, CENTER).r, 200);

            auto writer = [&]() -> PacketWriter& { return m_scene->get_write_packet().get_writer(); };
            ASSERT_TRUE(writer().set_transform(handle, make_translation({1.5f, 0.0f, 0.0f})));
            const Image moved = render(m_renderer);
            EXPECT_EQ(moved.get(CENTER, CENTER).r, 0);
            EXPECT_GT(moved.get(CENTER + 30, CENTER).r, 200);

            ASSERT_TRUE(writer().set_flags(handle, {}));
            EXPECT_EQ(render(m_renderer).get(CENTER + 30, CENTER).r, 0);
        }

        TEST_F(RendererPreviewTest, CullsBackFacesAndUnseenObjects) {
            const Affine3 turned(math::to_mat3(math::from_axis_angle({0.0f, 1.0f, 0.0f}, 3.1415927f)), {});
            const auto    one_sided = add(m_quad, create_unlit(RED), turned);
            EXPECT_EQ(render(m_renderer).get(CENTER, CENTER).r, 0);
            add(m_quad, create_unlit(GREEN, BlendMode::Opaque, true), turned);
            const auto green = render(m_renderer).get(CENTER, CENTER);
            EXPECT_GT(green.g, green.r + 60);

            ASSERT_TRUE(
                m_scene->get_write_packet().get_writer().set_transform(one_sided, make_translation({0.0f, 0.0f, 20.0f}))
            );
            EXPECT_EQ(render(m_renderer).get(CENTER, CENTER).r, green.r);
        }

        TEST_F(RendererPreviewTest, BlendsFromBackToFront) {
            add(m_quad, create_unlit(BLUE), make_translation({0.0f, 0.0f, -1.0f}));
            const auto green = create_unlit(Color(0.0f, 4.0f, 0.0f, 0.5f), BlendMode::Transparent);
            const auto red   = create_unlit(Color(4.0f, 0.0f, 0.0f, 0.9f), BlendMode::Transparent);
            add(m_quad, red, make_translation({0.0f, 0.0f, 1.0f}));
            add(m_quad, green, {});
            const Image image  = render(m_renderer);
            const auto  center = image.get(CENTER, CENTER);
            image.save("blending");
            EXPECT_GT(center.r, center.g);
            EXPECT_GT(center.g, 20);
            EXPECT_GT(center.b, 20);

            // The priority comes before the distance. The last green one covers the red one in front of it.
            const auto green_cover = create_unlit(Color(0.0f, 4.0f, 0.0f, 0.9f), BlendMode::Transparent);
            ASSERT_TRUE(m_scene->get_write_packet().get_writer().add_instance({
                .mesh          = m_quad,
                .materials     = {&green_cover, 1},
                .transform     = make_translation({0.0f, 0.0f, 0.5f}),
                .sort_priority = 1,
            }));
            const auto covered = render(m_renderer).get(CENTER, CENTER);
            EXPECT_GT(covered.g, covered.r);

            // Nothing behind an opaque object shines through.
            add(m_quad, create_unlit(GREEN), make_translation({0.0f, 0.0f, 2.0f}));
            const auto front = render(m_renderer).get(CENTER, CENTER);
            EXPECT_EQ(front.r, front.b);
        }

        TEST_F(RendererPreviewTest, LightsSurfacesThatFaceTheSun) {
            const auto white = create_material({}, {.base_color = {0.8f, 0.8f, 0.8f}, .roughness = 1.0f});
            const Quat turn  = math::from_axis_angle({0.0f, 1.0f, 0.0f}, 0.7853982f);
            add(m_cube, white, {math::to_mat3(turn), {}});
            m_scene->get_write_packet().set_sun({.direction = {1.0f, 0.0f, 0.0f}, .intensity = 4.0f});
            m_scene->get_write_packet().set_environment({.ambient_intensity = 0.02f});
            const Image image = render(m_renderer);
            image.save("sun");
            const auto left  = image.get(CENTER - 12, CENTER);
            const auto right = image.get(CENTER + 12, CENTER);
            EXPECT_GT(left.r, 120) << "The light travels to the right, so it hits the left side";
            EXPECT_LT(right.r, 60);
            EXPECT_GT(right.r, 5);
        }

        TEST_F(RendererPreviewTest, FollowsSettingsAndKeepsImagesOfSeveralRenderers) {
            add(m_quad, create_unlit({0.2f, 0.2f, 0.2f}), {});
            const u8 dark              = render(m_renderer).get(CENTER, CENTER).r;
            m_post_process.exposure.ev = -2.0f;
            const Image bright         = render(m_renderer);
            EXPECT_GT(bright.get(CENTER, CENTER).r, dark + 40);

            const RenderTarget   target{.width = SIZE, .height = SIZE, .format = rhi::Format::Rgba8Unorm};
            const RendererHandle second = m_system->create_renderer({.target = target}).value();
            EXPECT_EQ(render(second).get(CENTER, CENTER).r, bright.get(CENTER, CENTER).r);
        }

    } // namespace
} // namespace wmoge::render::test
